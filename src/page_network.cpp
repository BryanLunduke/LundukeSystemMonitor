// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "pages.hpp"

#include "draw.hpp"
#include "format.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace lsm {
namespace {

void triangle(const Cairo::RefPtr<Cairo::Context>& cr, double x, double y, bool up, Rgb color) {
  if (up) {
    cr->move_to(x + 4, y);
    cr->line_to(x, y + 7);
    cr->line_to(x + 8, y + 7);
  } else {
    cr->move_to(x, y);
    cr->line_to(x + 8, y);
    cr->line_to(x + 4, y + 7);
  }
  cr->close_path();
  cr->set_source_rgb(color.r, color.g, color.b);
  cr->fill();
}

}  // namespace

bool NetworkPage::on_draw(const Cairo::RefPtr<Cairo::Context>& cr) {
  const gint64 t0 = g_get_monotonic_time();
  const int W = std::max(1, get_allocated_width());
  const int H = std::max(1, get_allocated_height());
  const double m = 8;
  const double side = expanded_ ? std::min(280.0, (W - 2 * m) * 0.36) : 0;
  const double gap = side > 0 ? 8 : 0;
  const double left_w = W - 2 * m - side - gap;
  const double graph_h = std::max(90.0, (H - 2 * m - 6) * 0.58);
  const Rect graph{m, m, left_w, graph_h};
  const Rect ifaces{m, m + graph_h + 6, left_w, H - m - (m + graph_h + 6)};
  Rect g{graph.x + 8, graph.y + 30, graph.w - 16, graph.h - 52};
  if (g.h < 8) g.h = 8;
  if (Cairo::RefPtr<Cairo::Context> off = chrome_.begin(W, H, expanded_ ? 1 : 0)) {
    paint_bg(off, W, H);
    draw_panel(off, graph, theme::cyan);
    draw_grid(off, g, theme::cyan);
    triangle(off, graph.x + 12, graph.y + graph.h - 16, true, theme::cyan);
    show_text(*this, off, "receive", graph.x + 24, graph.y + graph.h - 18, "DejaVu Sans 8", theme::cyan);
    triangle(off, graph.x + 84, graph.y + graph.h - 16, false, theme::magenta);
    show_text(*this, off, "send", graph.x + 96, graph.y + graph.h - 18, "DejaVu Sans 8", theme::magenta);
    if (ifaces.h > 20) {
      draw_panel(off, ifaces, theme::cyan);
      show_text(*this, off, "INTERFACES", ifaces.x + 10, ifaces.y + 6, "DejaVu Sans Bold 9", theme::cyan);
    }
    if (side > 40) {
      const Rect talk{m + left_w + gap, m, side, H - 2 * m};
      draw_panel(off, talk, theme::cyan);
      show_text(*this, off, "TOP TALKERS", talk.x + 10, talk.y + 8, "DejaVu Sans Bold 9", theme::cyan);
      show_text(*this, off, "PROCESS", talk.x + 10, talk.y + 30, "DejaVu Sans 8", theme::muted);
      show_text(*this, off, "RX", talk.x + talk.w - 78, talk.y + 30, "DejaVu Sans 8", theme::muted, Align::Right);
      show_text(*this, off, "TX", talk.x + talk.w - 10, talk.y + 30, "DejaVu Sans 8", theme::muted, Align::Right);
    }
  }
  chrome_.paint(cr);
  std::string heading = "NETWORK";
  if (snap_ && !snap_->primary_iface.empty()) {
    const std::string full = heading + "   " + snap_->primary_iface;
    // The receive rate is anchored 130px from the right. On the usual page
    // the name fits beside it. At the smallest window the two meet, so the
    // name stays in the interface list instead of running through the rate.
    bool fits = true;
    if (snap_->has_delta) {
      auto px = [this](const std::string& text, const char* font) {
        auto layout = create_pango_layout(text);
        design_text_resolution(layout);
        layout->set_font_description(Pango::FontDescription(font));
        int tw = 0;
        int th = 0;
        layout->get_pixel_size(tw, th);
        return tw;
      };
      const std::string down = std::string("↓ ") + format_rate(snap_->rx_bps);
      // "1023.9 MB/s" is as wide as a normal rate gets. Measuring the live
      // string would hide the name when the rate grows from KB/s to MB/s
      // and show it again when the rate falls.
      const int down_w = std::max(px(down, "DejaVu Sans Mono Bold 10"),
                                  px("↓ 1023.9 MB/s", "DejaVu Sans Mono Bold 10"));
      const double down_left = graph.x + graph.w - 130 - down_w;
      const int head_w = px(full, "DejaVu Sans Bold 11");
      fits = graph.x + 10 + head_w + 12 < down_left;
    }
    if (fits) heading = full;
  }
  show_text(*this, cr, heading, graph.x + 10, graph.y + 6, "DejaVu Sans Bold 11", theme::cyan);
  if (snap_ && snap_->has_delta) {
    const std::string down = std::string("↓ ") + format_rate(snap_->rx_bps);
    const std::string up = std::string("↑ ") + format_rate(snap_->tx_bps);
    show_text(*this, cr, up, graph.x + graph.w - 10, graph.y + 8, "DejaVu Sans Mono Bold 10", theme::magenta,
              Align::Right);
    show_text(*this, cr, down, graph.x + graph.w - 130, graph.y + 8, "DejaVu Sans Mono Bold 10", theme::cyan,
              Align::Right);
  }
  if (hist_) stroke_mirror(cr, g, hist_->rx, hist_->tx, theme::cyan, theme::magenta);
  if (snap_) {
    const std::string session = "session  ↓ " + format_bytes(static_cast<double>(snap_->session_rx)) +
                                "   ↑ " + format_bytes(static_cast<double>(snap_->session_tx));
    show_text(*this, cr, session, graph.x + graph.w - 10, graph.y + graph.h - 18, "DejaVu Sans 8",
              theme::muted, Align::Right);
  }

  if (ifaces.h > 20) {
    double y = ifaces.y + 28;
    int shown = 0;
    if (snap_) {
      for (const Iface& iface : snap_->ifaces) {
        if (iface.name == "lo") continue;
        if (y > ifaces.y + ifaces.h - 16) break;
        const bool busy = iface.up && (iface.rx_bps + iface.tx_bps) > 512.0;
        const double radius = busy ? 4.2 : 3.2;
        if (busy) {
          cr->arc(ifaces.x + 16, y + 6, radius + 3.0, 0, 6.3);
          cr->set_source_rgba(theme::green.r, theme::green.g, theme::green.b, 0.28);
          cr->fill();
        }
        cr->arc(ifaces.x + 16, y + 6, radius, 0, 6.3);
        if (iface.up) cr->set_source_rgb(theme::green.r, theme::green.g, theme::green.b);
        else cr->set_source_rgb(theme::muted.r, theme::muted.g, theme::muted.b);
        cr->fill();
        show_text(*this, cr, iface.name, ifaces.x + 26, y, "DejaVu Sans Mono 9", theme::text);
        std::string detail;
        if (iface.has_signal) detail = std::to_string(iface.signal_dbm) + " dBm";
        else detail = format_speed(iface.speed_mbps);
        if (!detail.empty()) {
          show_text(*this, cr, detail, ifaces.x + 120, y, "DejaVu Sans 8", theme::muted);
        }
        const std::string tx = snap_->has_delta ? format_rate(iface.tx_bps) : "—";
        const std::string rx = snap_->has_delta ? format_rate(iface.rx_bps) : "—";
        show_text(*this, cr, tx, ifaces.x + ifaces.w - 10, y, "DejaVu Sans Mono 8", theme::magenta,
                  Align::Right);
        show_text(*this, cr, rx, ifaces.x + ifaces.w - 88, y, "DejaVu Sans Mono 8", theme::cyan,
                  Align::Right);
        y += 18;
        ++shown;
      }
    }
    if (shown == 0) {
      show_text(*this, cr, "No interfaces", ifaces.x + 12, ifaces.y + 30, "DejaVu Sans 9", theme::muted);
    }
  }

  if (side > 40) {
    const Rect talk{m + left_w + gap, m, side, H - 2 * m};
    // Per-process byte rates need a privileged packet counter (or root). Matching
    // /proc/net/tcp inodes to sockets would only show who is connected, and reading
    // every fd is expensive, so the column stays an em dash.
    show_text(*this, cr, "Per-process rates need a", talk.x + 10, talk.y + 58, "DejaVu Sans 8",
              theme::muted);
    show_text(*this, cr, "privileged counter.", talk.x + 10, talk.y + 74, "DejaVu Sans 8", theme::muted);
    show_text(*this, cr, "—", talk.x + 10, talk.y + 100, "DejaVu Sans Mono 9", theme::text);
    show_text(*this, cr, "—", talk.x + talk.w - 78, talk.y + 100, "DejaVu Sans Mono 9", theme::cyan,
              Align::Right);
    show_text(*this, cr, "—", talk.x + talk.w - 10, talk.y + 100, "DejaVu Sans Mono 9", theme::magenta,
              Align::Right);
  }
  log_frame("network", t0);
  return false;
}

}  // namespace lsm
