// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "sampler.hpp"

#include "sample.hpp"

#include <chrono>
#include <condition_variable>

namespace lsm {
namespace {

const Iface* find_iface(const std::vector<Iface>& ifaces, const std::string& name) {
  for (const Iface& iface : ifaces) {
    if (iface.name == name) return &iface;
  }
  return nullptr;
}

}  // namespace

Sampler::Sampler() = default;

Sampler::~Sampler() { stop(); }

void Sampler::start() {
  if (thread_.joinable()) return;
  stop_ = false;
  thread_ = std::thread([this] { run(); });
}

void Sampler::stop() {
  {
    // Take wait_mu_ so the flag cannot change between the waiter checking
    // its predicate and going to sleep, which would lose this wakeup.
    std::lock_guard<std::mutex> lock(wait_mu_);
    stop_ = true;
  }
  cv_.notify_all();
  if (thread_.joinable()) thread_.join();
}

void Sampler::set_interval_ms(int ms) {
  if (ms < 200) ms = 200;
  if (ms > 30000) ms = 30000;
  {
    std::lock_guard<std::mutex> lock(wait_mu_);
    interval_ms_ = ms;
    // Wake the current sleep so a shorter interval applies now instead of
    // after the previous, possibly long, wait runs out.
    kick_.fetch_add(1);
  }
  cv_.notify_all();
}

void Sampler::set_paused(bool paused) {
  {
    std::lock_guard<std::mutex> lock(wait_mu_);
    paused_ = paused;
  }
  cv_.notify_all();
}

bool Sampler::set_detail(int detail) {
  if (detail < -1) detail = -1;
  if (detail > 2) detail = 2;
  int previous = 0;
  bool increasing = false;
  int token = 0;
  {
    std::lock_guard<std::mutex> lock(wait_mu_);
    previous = detail_.exchange(detail);
    if (previous == detail) return false;
    increasing = detail > previous;
    token = kick_.fetch_add(1) + 1;
  }
  cv_.notify_all();
  // While updates are paused the sampler will not publish, so waiting would
  // freeze the window for the whole timeout. The new detail is used on resume.
  if (!increasing || !thread_.joinable() || paused_.load()) return false;
  std::unique_lock<std::mutex> lock(wait_mu_);
  cv_done_.wait_for(lock, std::chrono::milliseconds(500), [this, token] {
    return stop_.load() || done_kick_ >= token;
  });
  return done_kick_ >= token;
}

Snapshot Sampler::latest() const {
  std::lock_guard<std::mutex> lock(data_mu_);
  return latest_;
}

void Sampler::run() {
  Snapshot prev;
  bool have = false;
  while (!stop_) {
    if (paused_) {
      std::unique_lock<std::mutex> lock(wait_mu_);
      cv_.wait(lock, [this] { return stop_.load() || !paused_.load(); });
      continue;
    }
    const auto started = std::chrono::steady_clock::now();
    SampleOptions opt;
    const int my_kick = kick_.load();
    const int detail = detail_.load();
    opt.processes = detail >= 2 ? ProcessDetail::Full
                    : detail == 1 ? ProcessDetail::Resident
                    : detail == 0 ? ProcessDetail::Counts
                                  : ProcessDetail::None;
    opt.cache = opt.processes == ProcessDetail::Full ? &proc_cache_ : nullptr;
    opt.slow = !have_slow_ || started - last_slow_ >= std::chrono::seconds(5);
    Snapshot snap = sample_once("/proc", "/sys", have ? &prev : nullptr, opt);
    if (opt.slow) {
      last_slow_ = started;
      have_slow_ = true;
    }
    for (const Iface& iface : snap.ifaces) {
      if (!baseline_.count(iface.name)) baseline_[iface.name] = {iface.rx_bytes, iface.tx_bytes};
    }
    // Drop counters for interfaces that left, so a long session with virtual
    // devices cannot grow this map without bound.
    for (auto it = baseline_.begin(); it != baseline_.end();) {
      if (!find_iface(snap.ifaces, it->first)) it = baseline_.erase(it);
      else ++it;
    }
    if (const Iface* primary = find_iface(snap.ifaces, snap.primary_iface)) {
      auto it = baseline_.find(primary->name);
      if (it != baseline_.end()) {
        if (primary->rx_bytes >= it->second.first) snap.session_rx = primary->rx_bytes - it->second.first;
        if (primary->tx_bytes >= it->second.second) snap.session_tx = primary->tx_bytes - it->second.second;
      }
    }
    if (stop_) return;
    {
      std::lock_guard<std::mutex> lock(data_mu_);
      latest_ = snap;
    }
    {
      std::lock_guard<std::mutex> lock(wait_mu_);
      done_kick_ = my_kick;
    }
    cv_done_.notify_all();
    prev = std::move(snap);
    have = true;
    if (!stop_) dispatcher_.emit();
    const int interval = interval_ms_.load();
    const auto spent = std::chrono::steady_clock::now() - started;
    auto rest = std::chrono::milliseconds(interval) - spent;
    if (rest < std::chrono::milliseconds(1)) rest = std::chrono::milliseconds(1);
    const int seen_kick = kick_.load();
    std::unique_lock<std::mutex> lock(wait_mu_);
    cv_.wait_for(lock, rest, [this, seen_kick] {
      return stop_.load() || kick_.load() != seen_kick;
    });
  }
}

}  // namespace lsm
