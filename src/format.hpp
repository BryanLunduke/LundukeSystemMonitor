// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "model.hpp"

#include <cstdint>
#include <string>

namespace lsm {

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

}  // namespace lsm
