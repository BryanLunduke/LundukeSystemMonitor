// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include <string>
#include <vector>

namespace lsm {

// Result of reading argv before GTK starts. gtk holds the tokens GTK, GDK,
// and GLib should still see, not including argv[0].
struct ProgramArgs {
  bool help = false;
  bool version = false;
  bool self_test = false;
  bool startup_timing = false;
  bool ok = true;
  std::string message;
  std::string page;
  int width = -1;
  int height = -1;
  int interval_ms = -1;
  std::vector<std::string> gtk;
};

ProgramArgs parse_program_args(int argc, char** argv);

}  // namespace lsm
