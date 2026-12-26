// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "parse.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <limits>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace lsm {
namespace {

std::string trim_copy(const std::string& in) {
  std::size_t b = 0;
  while (b < in.size() && std::isspace(static_cast<unsigned char>(in[b]))) ++b;
  std::size_t e = in.size();
  while (e > b && std::isspace(static_cast<unsigned char>(in[e - 1]))) --e;
  return in.substr(b, e - b);
}

bool parse_u64(const char* begin, const char* end, uint64_t& out) {
  if (begin >= end) return false;
  while (begin < end && std::isspace(static_cast<unsigned char>(*begin))) ++begin;
  if (begin >= end) return false;
  uint64_t v = 0;
  auto res = std::from_chars(begin, end, v);
  if (res.ec != std::errc()) return false;
  out = v;
  return true;
}

bool parse_i64_token(const std::string& tok, int64_t& out) {
  if (tok.empty()) return false;
  int64_t v = 0;
  auto res = std::from_chars(tok.data(), tok.data() + tok.size(), v);
  if (res.ec != std::errc()) return false;
  out = v;
  return true;
}

bool parse_f64_token(const std::string& tok, double& out) {
  if (tok.empty()) return false;
  // from_chars accepts "70." and "-54." on libstdc++.
  double v = 0;
  auto res = std::from_chars(tok.data(), tok.data() + tok.size(), v);
  if (res.ec != std::errc() || !std::isfinite(v)) return false;
  out = v;
  return true;
}

std::string lower_copy(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

int cmp_proc(const Proc& a, const Proc& b, SortKey key, const std::string* a_name = nullptr,
             const std::string* b_name = nullptr) {
  int cmp = 0;
  switch (key) {
    case SortKey::Cpu:
      cmp = (a.cpu < b.cpu) ? -1 : (a.cpu > b.cpu ? 1 : 0);
      break;
    case SortKey::Mem:
      cmp = (a.rss_bytes < b.rss_bytes) ? -1 : (a.rss_bytes > b.rss_bytes ? 1 : 0);
      break;
    case SortKey::Pid:
      cmp = (a.pid < b.pid) ? -1 : (a.pid > b.pid ? 1 : 0);
      break;
    case SortKey::User:
      cmp = a.user.compare(b.user);
      break;
    case SortKey::Name:
      if (a_name && b_name) cmp = a_name->compare(*b_name);
      else cmp = lower_copy(a.name).compare(lower_copy(b.name));
      break;
  }
  if (cmp == 0) cmp = (a.pid < b.pid) ? -1 : (a.pid > b.pid ? 1 : 0);
  return cmp;
}

}  // namespace

bool parse_stat(const std::string& text, std::vector<CpuTimes>& out) {
  out.clear();
  std::istringstream lines(text);
  std::string line;
  while (std::getline(lines, line)) {
    if (line.size() < 4 || line.compare(0, 3, "cpu") != 0) continue;
    if (line.size() > 3 && line[3] != ' ' && (line[3] < '0' || line[3] > '9')) continue;
    std::istringstream in(line);
    CpuTimes cpu;
    if (!(in >> cpu.name)) continue;
    uint64_t* fields[] = {&cpu.user, &cpu.nice, &cpu.system, &cpu.idle,
                          &cpu.iowait, &cpu.irq, &cpu.softirq, &cpu.steal};
    bool any = false;
    for (uint64_t* field : fields) {
      if (!(in >> *field)) break;
      any = true;
    }
    if (!any) continue;
    out.push_back(cpu);
  }
  return !out.empty();
}

bool parse_meminfo(const std::string& text, MemRaw& out) {
  out = MemRaw();
  bool any = false;
  std::istringstream lines(text);
  std::string line;
  while (std::getline(lines, line)) {
    auto colon = line.find(':');
    if (colon == std::string::npos) continue;
    const std::string key = line.substr(0, colon);
    uint64_t kb = 0;
    if (!parse_u64(line.data() + colon + 1, line.data() + line.size(), kb)) continue;
    const uint64_t bytes = kb * 1024ull;
    any = true;
    if (key == "MemTotal") out.total = bytes;
    else if (key == "MemFree") out.free = bytes;
    else if (key == "MemAvailable") {
      out.available = bytes;
      out.has_available = true;
    } else if (key == "Buffers") out.buffers = bytes;
    else if (key == "Cached") out.cached = bytes;
    else if (key == "SwapTotal") out.swap_total = bytes;
    else if (key == "SwapFree") out.swap_free = bytes;
    else if (key == "Shmem") out.shmem = bytes;
    else if (key == "SReclaimable") out.sreclaimable = bytes;
    else if (key == "SUnreclaim") out.sunreclaim = bytes;
    else if (key == "KernelStack") out.kernel_stack = bytes;
    else if (key == "PageTables") out.page_tables = bytes;
    else if (key == "Percpu") out.percpu = bytes;
  }
  if (!out.has_available) out.available = out.free + out.buffers + out.cached;
  return any && out.total > 0;
}

bool parse_netdev(const std::string& text, std::vector<Iface>& out) {
  out.clear();
  std::istringstream lines(text);
  std::string line;
  while (std::getline(lines, line)) {
    auto colon = line.find(':');
    if (colon == std::string::npos) continue;
    Iface iface;
    iface.name = trim_copy(line.substr(0, colon));
    if (iface.name.empty() || iface.name == "face") continue;
    std::istringstream in(line.substr(colon + 1));
    uint64_t rx[8] = {};
    uint64_t tx[8] = {};
    bool ok = true;
    for (int i = 0; i < 8; ++i) {
      if (!(in >> rx[i])) ok = false;
    }
    for (int i = 0; i < 8; ++i) {
      if (!(in >> tx[i])) ok = false;
    }
    if (!ok) continue;
    iface.rx_bytes = rx[0];
    iface.tx_bytes = tx[0];
    out.push_back(iface);
  }
  return !out.empty();
}

bool parse_diskstats(const std::string& text, std::vector<Disk>& out) {
  out.clear();
  std::istringstream lines(text);
  std::string line;
  while (std::getline(lines, line)) {
    if (trim_copy(line).empty()) continue;
    std::istringstream in(line);
    int major = 0;
    int minor = 0;
    Disk disk;
    uint64_t reads_merged = 0;
    uint64_t time_read = 0;
    uint64_t writes_merged = 0;
    uint64_t time_write = 0;
    if (!(in >> major >> minor >> disk.name >> disk.reads >> reads_merged >> disk.sectors_read >>
          time_read >> disk.writes >> writes_merged >> disk.sectors_written >> time_write)) {
      continue;
    }
    out.push_back(disk);
  }
  return !out.empty();
}

bool parse_loadavg(const std::string& text, double& load1) {
  std::istringstream in(text);
  std::string tok;
  if (!(in >> tok)) return false;
  return parse_f64_token(tok, load1);
}

bool parse_uptime(const std::string& text, double& seconds) {
  std::istringstream in(text);
  std::string tok;
  if (!(in >> tok)) return false;
  return parse_f64_token(tok, seconds);
}

bool parse_pid_stat(const std::string& text, PidStat& out) {
  auto open = text.find('(');
  auto close = text.rfind(')');
  if (open == std::string::npos || close == std::string::npos || close < open || open == 0) {
    return false;
  }
  int64_t pid = 0;
  if (!parse_i64_token(trim_copy(text.substr(0, open)), pid) || pid <= 0 ||
      pid > std::numeric_limits<int>::max()) {
    return false;
  }
  out = PidStat();
  out.pid = static_cast<int>(pid);
  out.comm = text.substr(open + 1, close - open - 1);
  const char* p = text.data() + close + 1;
  const char* end = text.data() + text.size();
  auto skip_ws = [&] {
    while (p < end && std::isspace(static_cast<unsigned char>(*p))) ++p;
  };
  skip_ws();
  if (p >= end) return false;
  out.state = *p++;
  // Later fields include kernel addresses that do not fit in int64. Stop at
  // the first one; the fields we use are all before that.
  int64_t fields[24] = {};
  int n = 0;
  while (n < 24) {
    skip_ws();
    if (p >= end) break;
    int64_t v = 0;
    auto res = std::from_chars(p, end, v);
    if (res.ec != std::errc()) break;
    fields[n++] = v;
    p = res.ptr;
  }
  // ppid, pgrp, session, tty, tpgid, flags, minflt, cminflt, majflt, cmajflt,
  // utime, stime, cutime, cstime, priority, nice, num_threads, itreal, start, vsize, rss
  if (n < 17) return false;
  if (fields[0] < std::numeric_limits<int>::min() || fields[0] > std::numeric_limits<int>::max()) {
    return false;
  }
  out.ppid = static_cast<int>(fields[0]);
  out.utime = static_cast<uint64_t>(fields[10] < 0 ? 0 : fields[10]);
  out.stime = static_cast<uint64_t>(fields[11] < 0 ? 0 : fields[11]);
  out.nice = static_cast<int>(fields[15]);
  out.threads = static_cast<int>(fields[16] < 1 ? 1 : fields[16]);
  // starttime is the 19th field after state. It changes when the PID is
  // reused and stays the same across exec.
  if (n > 18 && fields[18] > 0) out.start = static_cast<uint64_t>(fields[18]);
  return true;
}

bool parse_pid_statm(const std::string& text, PidStatm& out) {
  std::istringstream in(text);
  uint64_t size = 0, resident = 0, shared = 0;
  if (!(in >> size >> resident >> shared)) return false;
  out.size_pages = size;
  out.resident_pages = resident;
  out.shared_pages = shared;
  return true;
}

bool parse_route(const std::string& text, std::string& iface) {
  iface.clear();
  std::istringstream lines(text);
  std::string line;
  bool header = true;
  while (std::getline(lines, line)) {
    if (trim_copy(line).empty()) continue;
    if (header) {
      header = false;
      continue;
    }
    std::istringstream in(line);
    std::string name;
    std::string dest;
    if (!(in >> name >> dest)) continue;
    if (dest == "00000000") {
      iface = name;
      return true;
    }
  }
  return false;
}

bool parse_wireless(const std::string& text, std::vector<std::pair<std::string, int>>& out) {
  out.clear();
  std::istringstream lines(text);
  std::string line;
  int n = 0;
  while (std::getline(lines, line)) {
    ++n;
    if (n <= 2) continue;
    auto colon = line.find(':');
    if (colon == std::string::npos) continue;
    std::string name = trim_copy(line.substr(0, colon));
    std::istringstream in(line.substr(colon + 1));
    std::string status, link, level;
    if (!(in >> status >> link >> level)) continue;
    double dbm = 0;
    if (!parse_f64_token(level, dbm)) continue;
    out.emplace_back(name, static_cast<int>(std::lround(dbm)));
  }
  return !out.empty();
}

bool parse_cpuinfo(const std::string& text, CpuInfo& out) {
  out = CpuInfo();
  std::unordered_set<std::string> cores;
  double mhz_sum = 0;
  int mhz_n = 0;
  std::string physical = "0";
  std::string core = "";
  bool in_cpu = false;
  auto finish = [&]() {
    if (!in_cpu) return;
    ++out.threads;
    if (!core.empty()) cores.insert(physical + ":" + core);
    in_cpu = false;
    core.clear();
  };
  std::istringstream lines(text);
  std::string line;
  while (std::getline(lines, line)) {
    if (trim_copy(line).empty()) {
      finish();
      continue;
    }
    auto colon = line.find(':');
    if (colon == std::string::npos) continue;
    std::string key = trim_copy(line.substr(0, colon));
    std::string val = trim_copy(line.substr(colon + 1));
    if (key == "processor") in_cpu = true;
    else if (key == "physical id") physical = val;
    else if (key == "core id") core = val;
    else if (key == "cpu MHz") {
      double mhz = 0;
      if (parse_f64_token(val, mhz)) {
        mhz_sum += mhz;
        ++mhz_n;
      }
    }
  }
  finish();
  out.cores = cores.empty() ? out.threads : static_cast<int>(cores.size());
  if (mhz_n > 0) out.mhz = mhz_sum / static_cast<double>(mhz_n);
  return out.threads > 0;
}

MemParts mem_parts(const MemRaw& raw) {
  MemParts parts;
  uint64_t cache = raw.buffers;
  if (raw.cached > raw.shmem) cache += raw.cached - raw.shmem;
  cache += raw.sreclaimable;
  uint64_t shared = raw.shmem;
  uint64_t kernel = raw.sunreclaim + raw.kernel_stack + raw.page_tables + raw.percpu;
  uint64_t free = raw.free;
  if (free > raw.total) free = raw.total;
  uint64_t sum = cache + shared + kernel + free;
  uint64_t apps = 0;
  if (sum > raw.total) {
    uint64_t over = sum - raw.total;
    if (cache >= over) {
      cache -= over;
    } else {
      over -= cache;
      cache = 0;
      if (kernel >= over) kernel -= over;
      else kernel = 0;
    }
  } else {
    apps = raw.total - sum;
  }
  parts.apps = apps;
  parts.kernel = kernel;
  parts.shared = shared;
  parts.cache = cache;
  parts.free = free;
  return parts;
}

void cpu_delta(CpuTimes& cur, const CpuTimes& prev) {
  if (cur.total() < prev.total() || cur.idle_all() < prev.idle_all() ||
      cur.kernel_ticks() < prev.kernel_ticks()) {
    cur.busy = 0;
    cur.kernel = 0;
    return;
  }
  const uint64_t dt = cur.total() - prev.total();
  if (dt == 0) {
    cur.busy = 0;
    cur.kernel = 0;
    return;
  }
  const uint64_t idle = cur.idle_all() - prev.idle_all();
  const uint64_t kern = cur.kernel_ticks() - prev.kernel_ticks();
  const uint64_t busy = dt > idle ? dt - idle : 0;
  cur.busy = 100.0 * static_cast<double>(busy) / static_cast<double>(dt);
  cur.kernel = 100.0 * static_cast<double>(kern) / static_cast<double>(dt);
}

double proc_cpu_percent(uint64_t ticks_prev, uint64_t ticks_cur, double dt_sec, long hz) {
  if (!(dt_sec > 0) || hz <= 0 || ticks_cur < ticks_prev) return 0;
  const double ticks = static_cast<double>(ticks_cur - ticks_prev);
  return 100.0 * ticks / (dt_sec * static_cast<double>(hz));
}

std::string display_name(const std::string& comm, const std::string& cmdline) {
  std::string args = trim_copy(cmdline);
  if (args.empty()) return comm.empty() ? "?" : comm;
  std::string argv0 = args;
  auto sp = args.find(' ');
  if (sp != std::string::npos) argv0 = args.substr(0, sp);
  auto slash = argv0.find_last_of('/');
  std::string base = slash == std::string::npos ? argv0 : argv0.substr(slash + 1);
  if (base.empty()) return comm.empty() ? "?" : comm;
  if (comm.empty() || comm == base) return base;
  if (base.size() > comm.size() && base.compare(0, comm.size(), comm) == 0) return base;
  return comm;
}

std::vector<FlatProc> flatten_processes(const std::vector<Proc>& procs,
                                        const std::string& filter, SortKey key,
                                        bool descending, bool tree) {
  const int n = static_cast<int>(procs.size());
  std::vector<char> match(static_cast<std::size_t>(n), 0);
  const std::string needle = lower_copy(trim_copy(filter));
  std::vector<std::string> lower_names;
  if (key == SortKey::Name) {
    lower_names.resize(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) lower_names[static_cast<std::size_t>(i)] = lower_copy(procs[static_cast<std::size_t>(i)].name);
  }
  for (int i = 0; i < n; ++i) {
    if (needle.empty()) {
      match[static_cast<std::size_t>(i)] = 1;
      continue;
    }
    const Proc& p = procs[static_cast<std::size_t>(i)];
    const std::string blob = lower_copy(p.name + " " + p.comm + " " + p.user + " " +
                                         std::to_string(p.pid) + " " + p.cmdline);
    if (blob.find(needle) != std::string::npos) match[static_cast<std::size_t>(i)] = 1;
  }

  std::unordered_map<int, int> index_of;
  index_of.reserve(static_cast<std::size_t>(n));
  for (int i = 0; i < n; ++i) index_of[procs[static_cast<std::size_t>(i)].pid] = i;

  std::vector<char> visible = match;
  if (tree && !needle.empty()) {
    for (int i = 0; i < n; ++i) {
      if (!match[static_cast<std::size_t>(i)]) continue;
      int guard = 0;
      int pid = procs[static_cast<std::size_t>(i)].ppid;
      while (guard++ < 64) {
        auto it = index_of.find(pid);
        if (it == index_of.end()) break;
        if (visible[static_cast<std::size_t>(it->second)]) break;
        visible[static_cast<std::size_t>(it->second)] = 1;
        pid = procs[static_cast<std::size_t>(it->second)].ppid;
      }
    }
  }

  auto better = [&](int a, int b) {
    const std::string* a_name =
        lower_names.empty() ? nullptr : &lower_names[static_cast<std::size_t>(a)];
    const std::string* b_name =
        lower_names.empty() ? nullptr : &lower_names[static_cast<std::size_t>(b)];
    int cmp = cmp_proc(procs[static_cast<std::size_t>(a)], procs[static_cast<std::size_t>(b)], key,
                       a_name, b_name);
    if (descending) cmp = -cmp;
    return cmp < 0;
  };

  std::vector<FlatProc> rows;
  if (!tree) {
    std::vector<int> ids;
    for (int i = 0; i < n; ++i) {
      if (visible[static_cast<std::size_t>(i)]) ids.push_back(i);
    }
    std::sort(ids.begin(), ids.end(), better);
    rows.reserve(ids.size());
    for (int id : ids) {
      FlatProc row;
      row.index = id;
      rows.push_back(row);
    }
    return rows;
  }

  std::unordered_map<int, std::vector<int>> kids;
  std::vector<int> roots;
  for (int i = 0; i < n; ++i) {
    const Proc& p = procs[static_cast<std::size_t>(i)];
    auto parent = index_of.find(p.ppid);
    if (p.ppid <= 0 || parent == index_of.end() || p.ppid == p.pid) roots.push_back(i);
    else kids[p.ppid].push_back(i);
  }
  std::sort(roots.begin(), roots.end(), better);
  for (auto& entry : kids) std::sort(entry.second.begin(), entry.second.end(), better);

  auto dfs = [&](auto&& self, int idx, int depth, const std::string& pad, bool last,
                 bool root) -> void {
    if (depth > 64) return;
    if (!visible[static_cast<std::size_t>(idx)]) return;
    FlatProc row;
    row.index = idx;
    row.depth = depth;
    if (!root) row.prefix = pad + (last ? "└ " : "├ ");
    rows.push_back(row);
    std::vector<int> next;
    auto it = kids.find(procs[static_cast<std::size_t>(idx)].pid);
    if (it != kids.end()) {
      for (int child : it->second) {
        if (visible[static_cast<std::size_t>(child)]) next.push_back(child);
      }
    }
    std::string child_pad = root ? std::string() : pad + (last ? "  " : "│ ");
    for (std::size_t i = 0; i < next.size(); ++i) {
      self(self, next[i], depth + 1, child_pad, i + 1 == next.size(), false);
    }
  };
  for (std::size_t i = 0; i < roots.size(); ++i) {
    dfs(dfs, roots[i], 0, "", i + 1 == roots.size(), true);
  }
  return rows;
}

}  // namespace lsm
