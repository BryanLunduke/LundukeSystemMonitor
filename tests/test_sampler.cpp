// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

// Regression tests for the sampler wakeup fixes (H2, L2).
// H2: stop/pause/resume/interval changes must not lose a wakeup.
// L2: a shorter interval must interrupt the previous sleep.

#include "sampler.hpp"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>

namespace {

int failures = 0;

void check(bool cond, const char* file, int line, const char* text) {
  if (cond) return;
  std::cerr << file << ":" << line << "  " << text << "\n";
  ++failures;
}

#define CHECK(cond) check(static_cast<bool>(cond), __FILE__, __LINE__, #cond)

using Clock = std::chrono::steady_clock;

double ms_since(Clock::time_point start) {
  return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

// Wait until latest() has a sample newer than seen. Returns false on timeout.
bool wait_new_sample(lsm::Sampler& sampler, double seen, int timeout_ms, double* out) {
  const auto start = Clock::now();
  while (ms_since(start) < timeout_ms) {
    const double when = sampler.latest().when;
    if (when != 0 && when != seen) {
      if (out) *out = when;
      return true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return false;
}

// Run stop() on a helper thread and fail if it does not finish in time.
bool stop_within(lsm::Sampler& sampler, int timeout_ms) {
  std::atomic<bool> done{false};
  std::thread joiner([&] {
    sampler.stop();
    done = true;
  });
  const auto start = Clock::now();
  while (!done.load() && ms_since(start) < timeout_ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  if (!done.load()) {
    std::cerr << "stop() did not return within " << timeout_ms << " ms\n";
    joiner.detach();
    return false;
  }
  joiner.join();
  return true;
}

}  // namespace


int main() {
  // Watchdog: a lost wakeup deadlocks join(), so bound the whole run.
  std::thread([] {
    std::this_thread::sleep_for(std::chrono::seconds(120));
    std::cerr << "sampler tests timed out (deadlock?)\n";
    std::_Exit(2);
  }).detach();

  // L2: switching from a long interval to a short one wakes immediately.
  {
    lsm::Sampler sampler;
    sampler.set_interval_ms(30000);
    sampler.set_detail(0);
    sampler.start();
    double first = 0;
    CHECK(wait_new_sample(sampler, 0, 5000, &first));
    // Let the thread settle into its long sleep.
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    const double before = sampler.latest().when;
    const auto t0 = Clock::now();
    sampler.set_interval_ms(200);
    double next = 0;
    const bool got = wait_new_sample(sampler, before, 5000, &next);
    const double took = ms_since(t0);
    CHECK(got);
    std::cout << "interval change woke after " << took << " ms\n";
    CHECK(took < 3000);
    CHECK(stop_within(sampler, 5000));
  }

  // H2: quit while paused returns promptly.
  for (int i = 0; i < 200; ++i) {
    lsm::Sampler sampler;
    sampler.set_interval_ms(30000);
    sampler.start();
    sampler.set_paused(true);
    if (i % 3 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    if (i % 3 == 1) std::this_thread::sleep_for(std::chrono::microseconds(200));
    if (!stop_within(sampler, 5000)) {
      CHECK(false);
      break;
    }
  }

  // H2: quit while running does not wait out a long interval.
  for (int i = 0; i < 50; ++i) {
    lsm::Sampler sampler;
    sampler.set_interval_ms(30000);
    sampler.start();
    std::this_thread::sleep_for(std::chrono::milliseconds(i % 7));
    const auto t0 = Clock::now();
    if (!stop_within(sampler, 5000)) {
      CHECK(false);
      break;
    }
    if (ms_since(t0) > 3000) {
      std::cerr << "stop while running took " << ms_since(t0) << " ms\n";
      CHECK(false);
      break;
    }
  }

  // H2/L2: tight pause/resume/interval/detail loop, then resume must sample.
  {
    lsm::Sampler sampler;
    sampler.set_interval_ms(1000);
    sampler.start();
    for (int i = 0; i < 3000; ++i) {
      sampler.set_paused(true);
      sampler.set_interval_ms((i % 2) ? 200 : 5000);
      sampler.set_detail(i % 3);
      sampler.set_paused(false);
      if (i % 50 == 0) std::this_thread::yield();
    }
    sampler.set_paused(false);
    sampler.set_interval_ms(200);
    double a = 0;
    CHECK(wait_new_sample(sampler, sampler.latest().when, 5000, &a));
    double b = 0;
    CHECK(wait_new_sample(sampler, a, 5000, &b));
    sampler.set_paused(true);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    sampler.set_paused(false);
    double c = 0;
    CHECK(wait_new_sample(sampler, sampler.latest().when, 5000, &c));
    CHECK(stop_within(sampler, 5000));
  }

  if (failures) {
    std::cerr << failures << " checks failed\n";
    return 1;
  }
  std::cout << "sampler tests ok\n";
  return 0;
}
