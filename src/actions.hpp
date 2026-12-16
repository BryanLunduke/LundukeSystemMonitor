// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include <cstdint>
#include <string>

namespace lsm {

struct ActionResult {
  bool ok = false;
  std::string message;
};

// SIGTERM or SIGKILL for a process this user owns. pid 1, this process,
// a zombie, and a PID whose start time no longer matches are refused.
// Permission errors come back in message. start 0 skips the identity check.
ActionResult signal_process(int pid, int sig, uint64_t start = 0);
ActionResult renice_process(int pid, int nice_value, uint64_t start = 0);

}  // namespace lsm
