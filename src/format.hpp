// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "model.hpp"

#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <string>

namespace lsm {

// snprintf with a C decimal point. GTK resets the process locale, and a
// comma in "1,2 GB" is not the number this program shows.
int format_c(char* buf, std::size_t n, const char* fmt, ...);

std::string format_bytes(double bytes);
std::string format_gb1(double bytes);
std::string format_gb_pair(uint64_t used, uint64_t total);
std::string format_rate(double bytes_per_sec);
std::string format_uptime(double seconds);
std::string format_count(uint64_t n);
std::string format_percent_int(double percent);
std::string format_cpu_cell(double percent);
std::string format_load(double load);
std::string format_freq(double mhz);
std::string format_speed(int mbps);
std::string summary_text(const Snapshot& snap, Page page, const Proc* selected);

// 0 at lo, 1 at hi. History graphs use this with lo=0 and hi=1, so 70% memory
// is 70% of the way up the plot, not pinned to either edge.
inline double unit_scale(double v, double lo, double hi) {
  if (!std::isfinite(v) || !std::isfinite(lo) || !std::isfinite(hi)) return 0;
  const double span = hi - lo;
  if (!(span > 0)) return 0;
  double t = (v - lo) / span;
  if (!std::isfinite(t)) return 0;
  if (t < 0) t = 0;
  if (t > 1) t = 1;
  return t;
}

}  // namespace lsm
