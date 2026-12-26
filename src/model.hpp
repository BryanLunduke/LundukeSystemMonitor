// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace lsm {

struct CpuTimes {
  std::string name;
  uint64_t user = 0;
  uint64_t nice = 0;
  uint64_t system = 0;
  uint64_t idle = 0;
  uint64_t iowait = 0;
  uint64_t irq = 0;
  uint64_t softirq = 0;
  uint64_t steal = 0;
  double busy = 0;
  double kernel = 0;

  uint64_t total() const {
    return user + nice + system + idle + iowait + irq + softirq + steal;
  }
  uint64_t idle_all() const { return idle + iowait; }
  uint64_t kernel_ticks() const { return system + irq + softirq; }
};

struct MemRaw {
  uint64_t total = 0;
  uint64_t free = 0;
  uint64_t available = 0;
  uint64_t buffers = 0;
  uint64_t cached = 0;
  uint64_t swap_total = 0;
  uint64_t swap_free = 0;
  uint64_t shmem = 0;
  uint64_t sreclaimable = 0;
  uint64_t sunreclaim = 0;
  uint64_t kernel_stack = 0;
  uint64_t page_tables = 0;
  uint64_t percpu = 0;
  bool has_available = false;
};

struct MemParts {
  uint64_t apps = 0;
  uint64_t kernel = 0;
  uint64_t shared = 0;
  uint64_t cache = 0;
  uint64_t free = 0;
};

struct Iface {
  std::string name;
  uint64_t rx_bytes = 0;
  uint64_t tx_bytes = 0;
  double rx_bps = 0;
  double tx_bps = 0;
  bool up = false;
  int speed_mbps = -1;
  bool has_signal = false;
  int signal_dbm = 0;
};

struct Disk {
  std::string name;
  uint64_t reads = 0;
  uint64_t sectors_read = 0;
  uint64_t writes = 0;
  uint64_t sectors_written = 0;
};

struct Proc {
  int pid = 0;
  int ppid = 0;
  unsigned uid = 0;
  std::string user;
  std::string comm;
  std::string name;
  std::string cmdline;
  char state = '?';
  int nice = 0;
  int threads = 1;
  uint64_t utime = 0;
  uint64_t stime = 0;
  // starttime from /proc. A reused PID has a new value. An exec does not.
  uint64_t start = 0;
  uint64_t rss_bytes = 0;
  double cpu = 0;
};

struct CpuInfo {
  int threads = 0;
  int cores = 0;
  double mhz = 0;
};

struct PidStat {
  int pid = 0;
  std::string comm;
  char state = '?';
  int ppid = 0;
  int nice = 0;
  int threads = 1;
  uint64_t utime = 0;
  uint64_t stime = 0;
  uint64_t start = 0;
};

struct PidStatm {
  uint64_t size_pages = 0;
  uint64_t resident_pages = 0;
  uint64_t shared_pages = 0;
};

enum class SortKey { Name, Pid, User, Cpu, Mem };

struct FlatProc {
  int index = 0;
  int depth = 0;
  std::string prefix;
};

struct Snapshot {
  double when = 0;
  bool has_delta = false;

  std::vector<CpuTimes> cpus;
  double cpu_busy = 0;
  double cpu_kernel = 0;
  double mhz = 0;
  int threads = 0;
  int cores = 0;
  double load1 = 0;
  bool has_load = false;
  double temp_c = -1;

  uint64_t mem_total = 0;
  uint64_t mem_free = 0;
  uint64_t mem_available = 0;
  uint64_t swap_total = 0;
  uint64_t swap_free = 0;
  MemParts mem;

  std::vector<Iface> ifaces;
  std::string primary_iface;
  double rx_bps = 0;
  double tx_bps = 0;
  uint64_t session_rx = 0;
  uint64_t session_tx = 0;

  std::vector<Disk> disks;
  // Monotonic time of the diskstats read these counters came from.
  // Fast samples copy the counters forward, so this stays at the last read.
  double disks_when = 0;
  double disk_read_bps = 0;
  double disk_write_bps = 0;

  std::vector<Proc> procs;
  // 0 counts, 1 resident sizes (and names for the largest), 2 full records.
  int process_detail = 0;
  // True when procs include command lines and owners.
  bool processes_detailed = false;
  int process_count = 0;
  int thread_count = 0;
  double uptime = 0;
};

struct History {
  static constexpr std::size_t cap = 90;
  std::vector<double> cpu;
  std::vector<double> kernel;
  std::vector<double> mem;
  std::vector<double> mem_plus;
  std::vector<double> rx;
  std::vector<double> tx;

  void push(double c, double k, double m, double mp, double r, double t) {
    auto add = [](std::vector<double>& v, double x) {
      if (v.capacity() < cap) v.reserve(cap);
      if (v.size() < cap) {
        v.push_back(x);
        return;
      }
      // Slide the window in place. Erasing the front moved every sample.
      for (std::size_t i = 1; i < v.size(); ++i) v[i - 1] = v[i];
      v.back() = x;
    };
    add(cpu, c);
    add(kernel, k);
    add(mem, m);
    add(mem_plus, mp);
    add(rx, r);
    add(tx, t);
  }
};

enum class Page { Overview, Cpu, Memory, Network, Processes };

inline const char* page_id(Page page) {
  switch (page) {
    case Page::Overview: return "overview";
    case Page::Cpu: return "cpu";
    case Page::Memory: return "memory";
    case Page::Network: return "network";
    case Page::Processes: return "processes";
  }
  return "overview";
}

inline const char* page_title(Page page) {
  switch (page) {
    case Page::Overview: return "System Monitor";
    case Page::Cpu: return "System Monitor — CPU";
    case Page::Memory: return "System Monitor — Memory";
    case Page::Network: return "System Monitor — Network";
    case Page::Processes: return "System Monitor — Processes";
  }
  return "System Monitor";
}

inline Page page_from_id(const std::string& id) {
  if (id == "cpu") return Page::Cpu;
  if (id == "memory") return Page::Memory;
  if (id == "network") return Page::Network;
  if (id == "processes") return Page::Processes;
  return Page::Overview;
}

}  // namespace lsm
