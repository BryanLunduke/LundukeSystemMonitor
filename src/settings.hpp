// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "model.hpp"

#include <string>

namespace lsm {

struct Settings {
  int width = 480;
  int height = 400;
  Page page = Page::Overview;
  bool always_on_top = false;
  bool compact = false;
  int interval_ms = 1000;
  bool tree = true;
  SortKey sort = SortKey::Cpu;
  bool sort_desc = true;
  bool confirm_end = true;

  void load();
  void save() const;
};

std::string config_directory();
std::string settings_path();

}  // namespace lsm
