// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "model.hpp"

namespace lsm {

// Read proc_root and sys_root (normally "/proc" and "/sys"). Rates and CPU
// percentages are filled when prev is the previous sample.
Snapshot sample_once(const std::string& proc_root, const std::string& sys_root, const Snapshot* prev);

// A usable gap between samples. A backward clock, or a gap long enough to be
// a suspend, is rejected so one sample cannot invent a huge or negative rate.
inline bool sample_gap_ok(double dt) { return dt > 0.0 && dt <= 120.0; }

}  // namespace lsm
