// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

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
  void arm_sweep() { sweep_ = 0; }
  bool advance_sweep() {
    if (sweep_ >= 1.0) return false;
    sweep_ += 0.34;
    if (sweep_ > 1.0) sweep_ = 1.0;
    return sweep_ < 1.0;
  }
  double sweep() const { return sweep_; }

 protected:
  const Snapshot* snap_ = nullptr;
  const History* hist_ = nullptr;
  bool expanded_ = false;
  double alert_ = 0;
  double sweep_ = 1;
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
