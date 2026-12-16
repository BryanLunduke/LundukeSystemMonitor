// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include <string>

namespace lsm {

struct ActionResult {
  bool ok = false;
  std::string message;
};

// SIGTERM or SIGKILL for a process this user owns. pid 1 and this process
// are refused. Permission errors come back in message.
ActionResult signal_process(int pid, int sig);
ActionResult renice_process(int pid, int nice_value);

}  // namespace lsm
