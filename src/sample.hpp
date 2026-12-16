// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "model.hpp"

namespace lsm {

// Read proc_root and sys_root (normally "/proc" and "/sys"). Rates and CPU
// percentages are filled when prev is the previous sample.
Snapshot sample_once(const std::string& proc_root, const std::string& sys_root, const Snapshot* prev);

}  // namespace lsm
