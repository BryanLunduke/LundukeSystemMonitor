// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "model.hpp"

#include <glibmm/dispatcher.h>

#include <atomic>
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
  Snapshot latest() const;
  Glib::Dispatcher& dispatcher() { return dispatcher_; }

 private:
  void run();

  mutable std::mutex data_mu_;
  std::mutex wait_mu_;
  std::condition_variable cv_;
  Snapshot latest_;
  std::atomic<int> interval_ms_{1000};
  std::atomic<bool> stop_{false};
  std::atomic<bool> paused_{false};
  std::thread thread_;
  Glib::Dispatcher dispatcher_;
  std::unordered_map<std::string, std::pair<uint64_t, uint64_t>> baseline_;
};

}  // namespace lsm
