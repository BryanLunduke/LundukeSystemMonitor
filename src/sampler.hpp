// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "sample.hpp"

#include <glibmm/dispatcher.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <utility>

namespace lsm {

// Samples /proc and /sys on a background thread and wakes the UI through a
// dispatcher. The UI copies latest() on that callback.
class Sampler {
 public:
  Sampler();
  ~Sampler();

  void start();
  void stop();
  void set_interval_ms(int ms);
  void set_paused(bool paused);
  // 0 counts, 1 resident sizes, 2 full process records. Increasing the
  // detail waits until that sample is published, so a newly shown page does
  // not draw the previous page's lighter data. Returns true when a fresh
  // sample was waited for.
  bool set_detail(int detail);
  Snapshot latest() const;
  Glib::Dispatcher& dispatcher() { return dispatcher_; }

 private:
  void run();

  mutable std::mutex data_mu_;
  std::mutex wait_mu_;
  std::condition_variable cv_;
  Snapshot latest_;
  std::atomic<int> interval_ms_{1000};
  std::atomic<int> detail_{0};
  std::atomic<int> kick_{0};
  int done_kick_ = 0;
  std::condition_variable cv_done_;
  std::atomic<bool> stop_{false};
  std::atomic<bool> paused_{false};
  std::thread thread_;
  Glib::Dispatcher dispatcher_;
  std::unordered_map<std::string, std::pair<uint64_t, uint64_t>> baseline_;
  ProcCache proc_cache_;
  std::chrono::steady_clock::time_point last_slow_{};
  bool have_slow_ = false;
};

}  // namespace lsm
