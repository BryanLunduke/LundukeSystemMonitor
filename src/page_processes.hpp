// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "model.hpp"
#include "settings.hpp"

#include <gtkmm/eventbox.h>

#include <memory>

namespace lsm {

class ProcessPage : public Gtk::EventBox {
 public:
  explicit ProcessPage(const Settings& settings);
  ~ProcessPage() override;

  void set_snapshot(const Snapshot* snap, bool expanded);
  // Drop rows that belonged to a lighter sample, so a page switch cannot
  // show another process's command line or a zeroed memory figure.
  void clear_for_sample();
  void set_expanded(bool expanded);
  void note_processes(const Snapshot* snap);
  const Proc* selected() const;
  bool tree() const;
  SortKey sort_key() const;
  bool sort_desc() const;
  void focus_filter();

  sigc::signal<void>& signal_end_task();
  sigc::signal<void, int>& signal_renice();
  sigc::signal<void>& signal_prefs();

 protected:
  void on_map() override;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace lsm
