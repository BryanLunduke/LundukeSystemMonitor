// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "draw.hpp"
#include "model.hpp"

#include <gtkmm/drawingarea.h>

#include <vector>

namespace lsm {

class PlotPage : public Gtk::DrawingArea {
 public:
  PlotPage() { set_hexpand(true); set_vexpand(true); }
  void set_data(const Snapshot* snap, const History* hist, bool expanded, double alert = 0) {
    snap_ = snap;
    hist_ = hist;
    expanded_ = expanded;
    alert_ = alert;
  }
  // Hidden pages do not keep a full-window image surface.
  void drop_chrome() { chrome_.clear(); }
 protected:
  const Snapshot* snap_ = nullptr;
  const History* hist_ = nullptr;
  bool expanded_ = false;
  double alert_ = 0;
  FrameCache chrome_;
};

class OverviewPage : public PlotPage {
 protected:
  bool on_draw(const Cairo::RefPtr<Cairo::Context>& cr) override;
};

class CpuPage : public PlotPage {
 public:
  // Moves the lamp heights toward the latest sample. True while still moving.
  bool ease_cores();

 protected:
  bool on_draw(const Cairo::RefPtr<Cairo::Context>& cr) override;

 private:
  std::vector<double> shown_cores_;
};

class MemoryPage : public PlotPage {
 protected:
  bool on_draw(const Cairo::RefPtr<Cairo::Context>& cr) override;
};

class NetworkPage : public PlotPage {
 protected:
  bool on_draw(const Cairo::RefPtr<Cairo::Context>& cr) override;
};

}  // namespace lsm
