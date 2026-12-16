// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "model.hpp"

#include <gtkmm/drawingarea.h>

namespace lsm {

class PlotPage : public Gtk::DrawingArea {
 public:
  PlotPage() { set_hexpand(true); set_vexpand(true); }
  void set_data(const Snapshot* snap, const History* hist, bool expanded) {
    snap_ = snap;
    hist_ = hist;
    expanded_ = expanded;
  }

 protected:
  const Snapshot* snap_ = nullptr;
  const History* hist_ = nullptr;
  bool expanded_ = false;
};

class OverviewPage : public PlotPage {
 protected:
  bool on_draw(const Cairo::RefPtr<Cairo::Context>& cr) override;
};

class CpuPage : public PlotPage {
 protected:
  bool on_draw(const Cairo::RefPtr<Cairo::Context>& cr) override;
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
