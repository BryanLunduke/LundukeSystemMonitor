// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "model.hpp"

#include <string>
#include <unordered_map>

namespace lsm {

// How much of each process to read. None skips the /proc walk entirely, for
// pages that do not show a process count. Counts reads stat only, for the
// wide status bar. Resident adds memory for biggest users. Full adds the
// command line and the owner.
enum class ProcessDetail { None = -1, Counts = 0, Resident = 1, Full = 2 };

// Identity of one process. starttime changes when the PID is reused.
// comm changes on exec. The sampler keeps this so a full scan does not
// re-read every command line every second.
struct ProcIdentity {
  uint64_t start = 0;
  // comm changes on exec. starttime does not, so the cache must watch both.
  std::string comm;
  std::string cmdline;
  std::string name;
  unsigned uid = 0;
  std::string user;
};

struct ProcCache {
  std::unordered_map<int, ProcIdentity> by_pid;
};

struct SampleOptions {
  ProcessDetail processes = ProcessDetail::Full;
  // cpuinfo, temperatures, route, wireless, and interface speed. Counters
  // are always read. Slow files are stable for several seconds.
  bool slow = true;
  ProcCache* cache = nullptr;
};

// Read proc_root and sys_root (normally "/proc" and "/sys"). Rates and CPU
// percentages are filled when prev is the previous sample. The default
// options read everything, which is what the tests use.
Snapshot sample_once(const std::string& proc_root, const std::string& sys_root, const Snapshot* prev,
                     SampleOptions opt = {});

// A usable gap between samples. A backward clock, or a gap long enough to be
// a suspend, is rejected so one sample cannot invent a huge or negative rate.
inline bool sample_gap_ok(double dt) { return dt > 0.0 && dt <= 120.0; }

}  // namespace lsm
