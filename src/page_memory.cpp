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

struct Part {
  const char* name;
  uint64_t bytes;
  Rgb color;
};

void square(const Cairo::RefPtr<Cairo::Context>& cr, double x, double y, double s, Rgb color, double a) {
  const double rad = std::min(1.5, s / 3);
  cr->begin_new_sub_path();
  cr->arc(x + s - rad, y + rad, rad, -kPi / 2, 0);
  cr->arc(x + s - rad, y + s - rad, rad, 0, kPi / 2);
  cr->arc(x + rad, y + s - rad, rad, kPi / 2, kPi);
  cr->arc(x + rad, y + rad, rad, kPi, 3 * kPi / 2);
  cr->close_path();
  cr->set_source_rgba(color.r, color.g, color.b, a);
  cr->fill();
}

void draw_parts(const Cairo::RefPtr<Cairo::Context>& cr, Gtk::Widget& widget, Rect area,
                const MemParts& parts) {
  const Part items[] = {
      {"Apps", parts.apps, theme::magenta}, {"Kernel", parts.kernel, theme::kernel},
      {"Shared", parts.shared, theme::shared}, {"Cache", parts.cache, theme::purple},
      {"Free", parts.free, theme::free_col},
  };
  uint64_t total = 0;
  for (const Part& item : items) total += item.bytes;
  const double bar_y = area.y + 2;
  const double bar_h = 14;
  int squares = static_cast<int>((area.w + 2) / 8.0);
  if (squares < 12) squares = 12;
  if (squares > 96) squares = 96;
  std::vector<int> count(5, 0);
  if (total == 0) {
    count[4] = squares;
  } else {
    std::vector<double> rem(5, 0);
    int used = 0;
    for (int i = 0; i < 5; ++i) {
      const double exact = squares * (static_cast<double>(items[i].bytes) / static_cast<double>(total));
      count[static_cast<std::size_t>(i)] = static_cast<int>(std::floor(exact));
      rem[static_cast<std::size_t>(i)] = exact - count[static_cast<std::size_t>(i)];
      used += count[static_cast<std::size_t>(i)];
    }
    while (used < squares) {
      int best = 0;
      for (int i = 1; i < 5; ++i) {
        if (rem[static_cast<std::size_t>(i)] > rem[static_cast<std::size_t>(best)]) best = i;
      }
      ++count[static_cast<std::size_t>(best)];
      rem[static_cast<std::size_t>(best)] = 0;
      ++used;
    }
  }
  const double gap = 2;
  double size = (area.w - gap * (squares - 1)) / squares;
  if (size > 9) size = 8;
  double x = area.x;
  for (int i = 0; i < 5; ++i) {
    for (int n = 0; n < count[static_cast<std::size_t>(i)]; ++n) {
      const double yoff = bar_y + (bar_h - size) / 2.0;
      square(cr, x, yoff, size, items[i].color, items[i].bytes == 0 && i == 4 ? 0.45 : 0.95);
      x += size + gap;
    }
  }
  double lx = area.x;
  const double ly = bar_y + bar_h + 8;
  for (const Part& item : items) {
    square(cr, lx, ly + 2, 8, item.color, 0.95);
    char buf[64];
    std::snprintf(buf, sizeof buf, "%s %.1f", item.name,
                  static_cast<double>(item.bytes) / (1024.0 * 1024.0 * 1024.0));
    const int tw = show_text(widget, cr, buf, lx + 12, ly, "DejaVu Sans 8", item.color);
    lx += 12 + tw + 14;
    if (lx > area.x + area.w - 20) break;
  }
}

}  // namespace

bool MemoryPage::on_draw(const Cairo::RefPtr<Cairo::Context>& cr) {
  const gint64 t0 = g_get_monotonic_time();
  const int W = std::max(1, get_allocated_width());
  const int H = std::max(1, get_allocated_height());
  const double m = 8;
  const double side = expanded_ ? std::min(280.0, (W - 2 * m) * 0.36) : 0;
  const double gap = side > 0 ? 8 : 0;
  const double left_w = W - 2 * m - side - gap;
  const double graph_h = std::max(90.0, (H - 2 * m - 6) * 0.60);
  const Rect graph{m, m, left_w, graph_h};
  const Rect parts{m, m + graph_h + 6, left_w, H - m - (m + graph_h + 6)};
  Rect g{graph.x + 8, graph.y + 30, graph.w - 16, graph.h - 52};
  if (g.h < 8) g.h = 8;
  if (Cairo::RefPtr<Cairo::Context> off = chrome_.begin(W, H, expanded_ ? 1 : 0)) {
    paint_bg(off, W, H);
    draw_panel(off, graph, theme::magenta);
    draw_grid(off, g, theme::magenta);
    show_text(*this, off, "MEMORY", graph.x + 10, graph.y + 6, "DejaVu Sans Bold 11", theme::magenta);
    if (parts.h > 24) {
      draw_panel(off, parts, theme::magenta);
      show_text(*this, off, "BREAKDOWN", parts.x + 10, parts.y + 6, "DejaVu Sans Bold 9", theme::magenta);
      show_text(*this, off, "GB", parts.x + parts.w - 10, parts.y + 7, "DejaVu Sans 8", theme::muted,
                Align::Right);
    }
    if (side > 40) {
      const Rect users{m + left_w + gap, m, side, H - 2 * m};
      draw_panel(off, users, theme::magenta);
      show_text(*this, off, "BIGGEST USERS", users.x + 10, users.y + 8, "DejaVu Sans Bold 9", theme::magenta);
      show_text(*this, off, "MEMORY", users.x + users.w - 10, users.y + 28, "DejaVu Sans 8", theme::muted,
                Align::Right);
      show_text(*this, off, "PROCESS", users.x + 10, users.y + 28, "DejaVu Sans 8", theme::muted);
    }
  }
  chrome_.paint(cr);
  if (snap_ && snap_->mem_total > 0) {
    const uint64_t used =
        snap_->mem_available <= snap_->mem_total ? snap_->mem_total - snap_->mem_available : 0;
    const std::string total_s = "/  " + format_gb1(static_cast<double>(snap_->mem_total));
    const std::string used_s = format_gb1(static_cast<double>(used));
    const double right = graph.x + graph.w - 10;
    const bool mem_hot = snap_->mem_total > 0 && used * 100 >= snap_->mem_total * 90;
    const Rgb used_color =
        mem_hot ? mix_rgb(theme::magenta, theme::amber, 0.35 + 0.65 * alert_) : theme::magenta;
    const int total_w =
        show_text(*this, cr, total_s, right, graph.y + 12, "DejaVu Sans Mono 10", theme::magenta, Align::Right);
    show_text(*this, cr, used_s, right - total_w - 8, graph.y + 4, "DejaVu Sans Mono Bold 16", used_color,
              Align::Right);
  }
  if (hist_) {
    // Dashed line is used+cache, which sits above the solid used line. The fill
    // under the solid line is the 0–100% used level.
    stroke_series(cr, g, hist_->mem_plus, 0, 1, theme::purple, 1.3, true, false, History::cap);
    stroke_series(cr, g, hist_->mem, 0, 1, theme::magenta, 1.6, false, true, History::cap);
  }
  if (snap_) {
    const uint64_t avail = snap_->mem_available;
    const uint64_t swap_used =
        snap_->swap_total > snap_->swap_free ? snap_->swap_total - snap_->swap_free : 0;
    show_text(*this, cr, "available  " + format_gb1(static_cast<double>(avail)), graph.x + 10,
              graph.y + graph.h - 18, "DejaVu Sans 8", theme::muted);
    show_text(*this, cr,
              "swap  " + format_gb_pair(swap_used, snap_->swap_total), graph.x + graph.w - 10,
              graph.y + graph.h - 18, "DejaVu Sans 8", theme::muted, Align::Right);
  }

  if (parts.h > 24 && snap_) {
    Rect bar{parts.x + 10, parts.y + 26, parts.w - 20, parts.h - 32};
    draw_parts(cr, *this, bar, snap_->mem);
  }

  if (side > 40) {
    const Rect users{m + left_w + gap, m, side, H - 2 * m};
    std::vector<const Proc*> top;
    if (snap_) {
      for (const Proc& proc : snap_->procs) {
        if (proc.rss_bytes > 0) top.push_back(&proc);
      }
      std::sort(top.begin(), top.end(), [](const Proc* a, const Proc* b) {
        if (a->rss_bytes != b->rss_bytes) return a->rss_bytes > b->rss_bytes;
        return a->pid < b->pid;
      });
      if (top.size() > 8) top.resize(8);
    }
    double y = users.y + 48;
    if (top.empty()) {
      show_text(*this, cr, "—", users.x + 10, y, "DejaVu Sans 9", theme::muted);
    }
    for (const Proc* proc : top) {
      if (y > users.y + users.h - 16) break;
      show_text(*this, cr, proc->name, users.x + 10, y, "DejaVu Sans Mono 8", theme::text, Align::Left,
                users.w - 100);
      show_text(*this, cr, format_bytes(static_cast<double>(proc->rss_bytes)), users.x + users.w - 10, y,
                "DejaVu Sans Mono 8", theme::magenta, Align::Right);
      y += 18;
    }
  }
  log_frame("memory", t0);
  return false;
}

}  // namespace lsm
