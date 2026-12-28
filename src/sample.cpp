// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "sample.hpp"

#include "parse.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <fstream>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace lsm {
namespace {

// Shorten text to at most max_bytes without cutting a multi-byte UTF-8
// character in half. A trailing incomplete sequence is dropped whole.
void truncate_utf8(std::string& text, std::size_t max_bytes) {
  if (text.size() <= max_bytes) return;
  std::size_t end = max_bytes;
  // Back up over continuation bytes (10xxxxxx) to the start of the character
  // that crosses the limit.
  while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) --end;
  text.resize(end);
}

double mono_seconds() {
  timespec ts{};
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) / 1e9;
}

// One buffer per sampler thread. Callers that need to keep the text copy it
// before the next read. Parsers only borrow it for the duration of the call.
const std::string& read_file(const std::string& path, std::size_t cap) {
  static thread_local std::string out;
  out.clear();
  const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) return out;
  char buf[4096];
  while (out.size() < cap) {
    const std::size_t room = cap - out.size();
    const std::size_t chunk = room < sizeof buf ? room : sizeof buf;
    const ssize_t n = read(fd, buf, chunk);
    if (n < 0) {
      if (errno == EINTR) continue;
      break;
    }
    if (n == 0) break;
    out.append(buf, buf + n);
  }
  close(fd);
  return out;
}

std::string join_path(const std::string& a, const std::string& b) {
  if (a.empty() || a == "/") return "/" + b;
  if (a.back() == '/') return a + b;
  return a + "/" + b;
}

// Whole disks are directories of /sys/block. Partitions live under those
// directories, so adding them on top of the disk would count the same bytes twice.
std::unordered_set<std::string> whole_disks(const std::string& sys_root) {
  std::unordered_set<std::string> names;
  DIR* dir = opendir(join_path(sys_root, "block").c_str());
  if (!dir) return names;
  while (dirent* de = readdir(dir)) {
    if (de->d_name[0] == '.') continue;
    names.insert(de->d_name);
  }
  closedir(dir);
  return names;
}

bool disk_counts(const std::string& name, const std::unordered_set<std::string>& whole) {
  if (name.compare(0, 4, "loop") == 0) return false;
  if (!whole.empty() && !whole.count(name)) return false;
  return true;
}

bool all_digits(const char* s) {
  if (!s || !*s) return false;
  for (const char* p = s; *p; ++p) {
    if (*p < '0' || *p > '9') return false;
  }
  return true;
}

class Passwd {
 public:
  std::string name(unsigned uid) {
    load();
    auto it = names_.find(uid);
    if (it == names_.end()) return std::to_string(uid);
    return it->second;
  }

 private:
  void load() {
    if (loaded_) return;
    loaded_ = true;
    std::ifstream in("/etc/passwd");
    std::string line;
    while (std::getline(in, line)) {
      if (line.empty() || line[0] == '#') continue;
      auto c1 = line.find(':');
      if (c1 == std::string::npos) continue;
      auto c2 = line.find(':', c1 + 1);
      if (c2 == std::string::npos) continue;
      auto c3 = line.find(':', c2 + 1);
      if (c3 == std::string::npos) continue;
      unsigned long uid = 0;
      try {
        uid = std::stoul(line.substr(c2 + 1, c3 - c2 - 1));
      } catch (...) {
        continue;
      }
      if (!names_.count(static_cast<unsigned>(uid))) {
        names_[static_cast<unsigned>(uid)] = line.substr(0, c1);
      }
    }
  }

  bool loaded_ = false;
  std::unordered_map<unsigned, std::string> names_;
};

Passwd& passwd() {
  static Passwd cache;
  return cache;
}

unsigned owner_of(const std::string& path) {
  struct stat st {};
  if (stat(path.c_str(), &st) != 0) return 0;
  return static_cast<unsigned>(st.st_uid);
}

int read_int_file(const std::string& path, int fallback) {
  const std::string& text = read_file(path, 64);
  if (text.empty()) return fallback;
  try {
    size_t idx = 0;
    int v = std::stoi(text, &idx);
    return v;
  } catch (...) {
    return fallback;
  }
}

std::string trim_line(const std::string& text) {
  std::string s = text;
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
  return s;
}

const Iface* find_iface(const std::vector<Iface>& ifaces, const std::string& name) {
  for (const Iface& iface : ifaces) {
    if (iface.name == name) return &iface;
  }
  return nullptr;
}

const Proc* find_proc(const std::vector<Proc>& procs, int pid) {
  for (const Proc& proc : procs) {
    if (proc.pid == pid) return &proc;
  }
  return nullptr;
}

const CpuTimes* find_cpu(const std::vector<CpuTimes>& cpus, const std::string& name) {
  for (const CpuTimes& cpu : cpus) {
    if (cpu.name == name) return &cpu;
  }
  return nullptr;
}

const Disk* find_disk(const std::vector<Disk>& disks, const std::string& name) {
  for (const Disk& disk : disks) {
    if (disk.name == name) return &disk;
  }
  return nullptr;
}

double read_temp(const std::string& sys_root) {
  const std::string thermal = join_path(sys_root, "class/thermal");
  DIR* dir = opendir(thermal.c_str());
  if (!dir) return -1;
  double best = -1;
  bool preferred = false;
  while (dirent* de = readdir(dir)) {
    if (std::strncmp(de->d_name, "thermal_zone", 12) != 0) continue;
    const std::string base = join_path(thermal, de->d_name);
    const std::string type = trim_line(read_file(join_path(base, "type"), 128));
    const int milli = read_int_file(join_path(base, "temp"), -1000000);
    if (milli < 0) continue;
    const double c = static_cast<double>(milli) / 1000.0;
    if (c < 1 || c > 140) continue;
    const bool want = type.find("x86_pkg") != std::string::npos ||
                      type.find("cpu") != std::string::npos ||
                      type.find("coretemp") != std::string::npos ||
                      type.find("k10temp") != std::string::npos;
    if (want && (!preferred || c > best)) {
      preferred = true;
      best = c;
    } else if (!preferred && c > best) {
      best = c;
    }
  }
  closedir(dir);
  return best;
}

}  // namespace

Snapshot sample_once(const std::string& proc_root, const std::string& sys_root, const Snapshot* prev,
                     SampleOptions opt) {
  Snapshot snap;
  snap.when = mono_seconds();
  const long hz = sysconf(_SC_CLK_TCK);
  const long page = sysconf(_SC_PAGESIZE);
  const double dt = prev ? snap.when - prev->when : 0;

  std::vector<CpuTimes> cpus;
  if (parse_stat(read_file(join_path(proc_root, "stat"), 1 << 20), cpus)) {
    // Sort before the delta. The previous snapshot is stored sorted, and
    // /proc/stat is not required to list cores in numeric order.
    if (cpus.size() > 2) {
      std::stable_sort(cpus.begin() + 1, cpus.end(), [](const CpuTimes& a, const CpuTimes& b) {
        auto id = [](const std::string& name) {
          long n = 0;
          bool any = false;
          for (char ch : name) {
            if (ch >= '0' && ch <= '9') {
              if (n < 100000000L) n = n * 10 + (ch - '0');
              any = true;
            }
          }
          return any ? n : 0;
        };
        return id(a.name) < id(b.name);
      });
    }
    if (prev && sample_gap_ok(dt)) {
      bool matched_total = false;
      for (CpuTimes& cpu : cpus) {
        if (const CpuTimes* old = find_cpu(prev->cpus, cpu.name)) {
          cpu_delta(cpu, *old);
          if (cpu.name == "cpu") matched_total = true;
        }
      }
      snap.has_delta = matched_total;
    }
    snap.cpus = std::move(cpus);
    if (!snap.cpus.empty()) {
      snap.cpu_busy = snap.cpus[0].busy;
      snap.cpu_kernel = snap.cpus[0].kernel;
      snap.threads = snap.cpus.size() > 1 ? static_cast<int>(snap.cpus.size()) - 1 : 1;
    }
  }

  const bool slow = opt.slow || !prev;
  if (slow) {
    CpuInfo info;
    if (parse_cpuinfo(read_file(join_path(proc_root, "cpuinfo"), 1 << 20), info)) {
      snap.cores = info.cores;
      snap.mhz = info.mhz;
      if (snap.threads == 0) snap.threads = info.threads;
    } else {
      snap.cores = snap.threads;
    }
  } else {
    snap.cores = prev->cores;
    snap.mhz = prev->mhz;
    if (snap.threads == 0) snap.threads = prev->threads;
  }
  if (snap.cores <= 0) snap.cores = snap.threads;

  double load = 0;
  if (parse_loadavg(read_file(join_path(proc_root, "loadavg"), 256), load)) {
    snap.load1 = load;
    snap.has_load = true;
  }
  double up = 0;
  if (parse_uptime(read_file(join_path(proc_root, "uptime"), 256), up)) snap.uptime = up;

  MemRaw mem;
  if (parse_meminfo(read_file(join_path(proc_root, "meminfo"), 1 << 16), mem)) {
    snap.mem_total = mem.total;
    snap.mem_free = mem.free;
    snap.mem_available = mem.available;
    snap.swap_total = mem.swap_total;
    snap.swap_free = mem.swap_free;
    snap.mem = mem_parts(mem);
  }

  parse_netdev(read_file(join_path(proc_root, "net/dev"), 1 << 16), snap.ifaces);
  std::vector<std::pair<std::string, int>> wifi;
  bool wireless_read = slow;
  if (slow) parse_wireless(read_file(join_path(proc_root, "net/wireless"), 1 << 16), wifi);
  for (Iface& iface : snap.ifaces) {
    const bool known = !slow && prev && find_iface(prev->ifaces, iface.name) != nullptr;
    if (!known) {
      // A new interface cannot wait for the slow refresh or it looks down.
      if (!wireless_read) {
        parse_wireless(read_file(join_path(proc_root, "net/wireless"), 1 << 16), wifi);
        wireless_read = true;
      }
      const std::string base = join_path(join_path(sys_root, "class/net"), iface.name);
      const std::string state = trim_line(read_file(join_path(base, "operstate"), 64));
      iface.up = state == "up" || state == "unknown";
      const int speed = read_int_file(join_path(base, "speed"), -1);
      iface.speed_mbps = speed > 0 ? speed : -1;
      for (const auto& item : wifi) {
        if (item.first == iface.name) {
          iface.has_signal = true;
          iface.signal_dbm = item.second;
        }
      }
    } else if (const Iface* old = find_iface(prev->ifaces, iface.name)) {
      iface.up = old->up;
      iface.speed_mbps = old->speed_mbps;
      iface.has_signal = old->has_signal;
      iface.signal_dbm = old->signal_dbm;
    }
    if (prev && sample_gap_ok(dt)) {
      if (const Iface* old = find_iface(prev->ifaces, iface.name)) {
        if (iface.rx_bytes >= old->rx_bytes) {
          iface.rx_bps = static_cast<double>(iface.rx_bytes - old->rx_bytes) / dt;
        }
        if (iface.tx_bytes >= old->tx_bytes) {
          iface.tx_bps = static_cast<double>(iface.tx_bytes - old->tx_bytes) / dt;
        }
      }
    }
  }
  std::string route;
  if (slow) parse_route(read_file(join_path(proc_root, "net/route"), 1 << 16), route);
  else route = prev->primary_iface;
  const Iface* primary = nullptr;
  if (!route.empty() && route != "lo") primary = find_iface(snap.ifaces, route);
  if (!primary) {
    uint64_t best = 0;
    for (const Iface& iface : snap.ifaces) {
      if (iface.name == "lo") continue;
      const uint64_t n = iface.rx_bytes + iface.tx_bytes;
      if (!primary || n > best) {
        primary = &iface;
        best = n;
      }
    }
  }
  if (primary) {
    snap.primary_iface = primary->name;
    snap.rx_bps = primary->rx_bps;
    snap.tx_bps = primary->tx_bps;
  }

  if (slow) {
    parse_diskstats(read_file(join_path(proc_root, "diskstats"), 1 << 16), snap.disks);
    snap.disks_when = snap.when;
    // The counters above are compared with the previous diskstats read, which
    // the fast samples copy forward. That span is several CPU intervals, so
    // dividing by the last sample gap makes the rate several times too high.
    const double disk_dt = prev ? snap.when - prev->disks_when : 0;
    if (prev && prev->disks_when > 0 && sample_gap_ok(disk_dt)) {
      const std::unordered_set<std::string> whole = whole_disks(sys_root);
      uint64_t read_sectors = 0;
      uint64_t write_sectors = 0;
      for (const Disk& disk : snap.disks) {
        if (!disk_counts(disk.name, whole)) continue;
        const Disk* old = find_disk(prev->disks, disk.name);
        if (!old) continue;
        if (disk.sectors_read >= old->sectors_read) read_sectors += disk.sectors_read - old->sectors_read;
        if (disk.sectors_written >= old->sectors_written) {
          write_sectors += disk.sectors_written - old->sectors_written;
        }
      }
      snap.disk_read_bps = static_cast<double>(read_sectors) * 512.0 / disk_dt;
      snap.disk_write_bps = static_cast<double>(write_sectors) * 512.0 / disk_dt;
    }
    snap.temp_c = read_temp(sys_root);
  } else {
    snap.disks = prev->disks;
    snap.disks_when = prev->disks_when;
    snap.disk_read_bps = prev->disk_read_bps;
    snap.disk_write_bps = prev->disk_write_bps;
    snap.temp_c = prev->temp_c;
  }

  snap.process_detail = static_cast<int>(opt.processes);
  snap.processes_detailed = opt.processes == ProcessDetail::Full;
  if (opt.processes == ProcessDetail::None) {
    snap.process_count = 0;
    snap.thread_count = 0;
    return snap;
  }
  std::unordered_map<int, std::size_t> prev_index;
  if (prev && prev->procs.size() > 8) {
    prev_index.reserve(prev->procs.size());
    for (std::size_t i = 0; i < prev->procs.size(); ++i) prev_index[prev->procs[i].pid] = i;
  }
  auto previous = [&](int pid) -> const Proc* {
    if (!prev) return nullptr;
    if (!prev_index.empty()) {
      auto it = prev_index.find(pid);
      if (it == prev_index.end()) return nullptr;
      return &prev->procs[it->second];
    }
    return find_proc(prev->procs, pid);
  };
  std::unordered_set<int> seen;
  DIR* dir = opendir(proc_root.c_str());
  if (dir) {
    std::string pid_dir;
    std::string file;
    auto under = [&](const std::string& dir_path, const char* leaf) -> const std::string& {
      file = dir_path;
      file += '/';
      file += leaf;
      return file;
    };
    while (dirent* de = readdir(dir)) {
      if (!all_digits(de->d_name)) continue;
      pid_dir = proc_root;
      if (pid_dir.empty() || pid_dir.back() != '/') pid_dir += '/';
      pid_dir += de->d_name;
      PidStat st;
      if (!parse_pid_stat(read_file(under(pid_dir, "stat"), 4096), st)) continue;
      Proc proc;
      proc.pid = st.pid;
      proc.ppid = st.ppid;
      proc.comm = st.comm;
      proc.name = st.comm.empty() ? "?" : st.comm;
      proc.state = st.state;
      proc.nice = st.nice;
      proc.threads = st.threads;
      proc.utime = st.utime;
      proc.stime = st.stime;
      proc.start = st.start;
      if (opt.processes == ProcessDetail::Full) {
        bool reused = false;
        if (opt.cache && st.start > 0) {
          auto it = opt.cache->by_pid.find(st.pid);
          if (it != opt.cache->by_pid.end() && it->second.start == st.start &&
              it->second.comm == st.comm) {
            proc.cmdline = it->second.cmdline;
            proc.name = it->second.name;
            proc.uid = it->second.uid;
            proc.user = it->second.user;
            reused = true;
          }
        }
        if (!reused) {
          std::string cmdline = read_file(under(pid_dir, "cmdline"), 512);
          for (char& c : cmdline) {
            if (c == '\0') c = ' ';
          }
          while (!cmdline.empty() && cmdline.back() == ' ') cmdline.pop_back();
          truncate_utf8(cmdline, 180);
          proc.cmdline = cmdline;
          proc.name = display_name(st.comm, cmdline);
          proc.uid = owner_of(pid_dir);
          proc.user = passwd().name(proc.uid);
          if (opt.cache && st.start > 0) {
            ProcIdentity id;
            id.start = st.start;
            id.comm = st.comm;
            id.cmdline = proc.cmdline;
            id.name = proc.name;
            id.uid = proc.uid;
            id.user = proc.user;
            opt.cache->by_pid[st.pid] = std::move(id);
          }
        }
      }
      if (opt.processes != ProcessDetail::Counts) {
        PidStatm stm;
        if (parse_pid_statm(read_file(under(pid_dir, "statm"), 256), stm) && page > 0) {
          proc.rss_bytes = stm.resident_pages * static_cast<uint64_t>(page);
        }
      }
      if (prev && sample_gap_ok(dt) && hz > 0) {
        if (const Proc* old = previous(proc.pid)) {
          // A reused PID starts its clocks over. The previous ticks belong
          // to a different process, so the first sample stays at zero.
          if (proc.start > 0 && old->start == proc.start) {
            proc.cpu = proc_cpu_percent(old->utime + old->stime, proc.utime + proc.stime, dt, hz);
          }
        }
      }
      snap.thread_count += proc.threads > 0 ? proc.threads : 1;
      seen.insert(proc.pid);
      snap.procs.push_back(std::move(proc));
    }
    closedir(dir);
  }
  if (opt.cache) {
    for (auto it = opt.cache->by_pid.begin(); it != opt.cache->by_pid.end();) {
      if (!seen.count(it->first)) it = opt.cache->by_pid.erase(it);
      else ++it;
    }
  }
  snap.process_count = static_cast<int>(snap.procs.size());
  // Names on the memory page come from the command line of the largest
  // processes only, so the rest of the scan can stay a stat plus statm.
  if (opt.processes == ProcessDetail::Resident && !snap.procs.empty()) {
    std::vector<std::size_t> order(snap.procs.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
      const Proc& pa = snap.procs[a];
      const Proc& pb = snap.procs[b];
      if (pa.rss_bytes != pb.rss_bytes) return pa.rss_bytes > pb.rss_bytes;
      return pa.pid < pb.pid;
    });
    const std::size_t n = std::min<std::size_t>(8, order.size());
    for (std::size_t i = 0; i < n; ++i) {
      Proc& proc = snap.procs[order[i]];
      if (proc.rss_bytes == 0) break;
      std::string cmdline =
          read_file(join_path(join_path(proc_root, std::to_string(proc.pid)), "cmdline"), 512);
      for (char& c : cmdline) {
        if (c == '\0') c = ' ';
      }
      while (!cmdline.empty() && cmdline.back() == ' ') cmdline.pop_back();
      truncate_utf8(cmdline, 180);
      proc.cmdline = cmdline;
      proc.name = display_name(proc.comm, cmdline);
    }
  }
  return snap;
}

}  // namespace lsm
