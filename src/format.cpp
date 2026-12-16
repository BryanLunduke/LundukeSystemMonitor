// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "format.hpp"

#include <algorithm>
#include <clocale>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <sstream>

namespace lsm {
namespace {

constexpr double kKb = 1024.0;
constexpr double kMb = 1024.0 * 1024.0;
constexpr double kGb = 1024.0 * 1024.0 * 1024.0;

std::string buf_string(const char* buf) { return std::string(buf); }

locale_t c_numeric() {
  static locale_t loc = newlocale(LC_NUMERIC_MASK, "C", nullptr);
  return loc;
}

}  // namespace

int format_c(char* buf, std::size_t n, const char* fmt, ...) {
  locale_t prev = nullptr;
  if (c_numeric() != nullptr) prev = uselocale(c_numeric());
  va_list ap;
  va_start(ap, fmt);
  const int wrote = std::vsnprintf(buf, n, fmt, ap);
  va_end(ap);
  if (prev != nullptr) uselocale(prev);
  return wrote;
}

std::string format_bytes(double bytes) {
  if (!(bytes > 0)) return "0 B";
  char buf[64];
  if (bytes >= 10 * kGb) format_c(buf, sizeof buf, "%.1f GB", bytes / kGb);
  else if (bytes >= kGb) format_c(buf, sizeof buf, "%.2f GB", bytes / kGb);
  else if (bytes >= kMb) format_c(buf, sizeof buf, "%.1f MB", bytes / kMb);
  else if (bytes >= kKb) format_c(buf, sizeof buf, "%.1f KB", bytes / kKb);
  else format_c(buf, sizeof buf, "%.0f B", bytes);
  return buf_string(buf);
}

std::string format_gb1(double bytes) {
  if (!(bytes > 0)) return "0.0 GB";
  char buf[64];
  format_c(buf, sizeof buf, "%.1f GB", bytes / kGb);
  return buf_string(buf);
}

std::string format_gb_pair(uint64_t used, uint64_t total) {
  char buf[80];
  format_c(buf, sizeof buf, "%.1f / %.1f GB",
                static_cast<double>(used) / kGb, static_cast<double>(total) / kGb);
  return buf_string(buf);
}

std::string format_rate(double bytes_per_sec) {
  if (!(bytes_per_sec > 0.5)) return "0 KB/s";
  char buf[64];
  if (bytes_per_sec >= kGb) format_c(buf, sizeof buf, "%.1f GB/s", bytes_per_sec / kGb);
  else if (bytes_per_sec >= kMb) format_c(buf, sizeof buf, "%.1f MB/s", bytes_per_sec / kMb);
  else if (bytes_per_sec >= 10 * kKb) {
    format_c(buf, sizeof buf, "%.0f KB/s", bytes_per_sec / kKb);
  } else if (bytes_per_sec >= 100.0) {
    format_c(buf, sizeof buf, "%.1f KB/s", bytes_per_sec / kKb);
  } else {
    format_c(buf, sizeof buf, "%.0f B/s", bytes_per_sec);
  }
  return buf_string(buf);
}

std::string format_uptime(double seconds) {
  if (!(seconds > 0)) return "0m 00s";
  auto whole = static_cast<long long>(seconds);
  if (whole < 0) whole = 0;
  const long long days = whole / 86400;
  whole %= 86400;
  const long long hours = whole / 3600;
  whole %= 3600;
  const long long mins = whole / 60;
  const long long secs = whole % 60;
  char buf[64];
  if (days > 0) format_c(buf, sizeof buf, "%lldd %02lld:%02lld", days, hours, mins);
  else if (hours > 0) format_c(buf, sizeof buf, "%lld:%02lld", hours, mins);
  else format_c(buf, sizeof buf, "%lldm %02llds", mins, secs);
  return buf_string(buf);
}

std::string format_count(uint64_t n) {
  std::string digits = std::to_string(n);
  std::string out;
  int group = 0;
  for (int i = static_cast<int>(digits.size()) - 1; i >= 0; --i) {
    if (group == 3) {
      out.push_back(',');
      group = 0;
    }
    out.push_back(digits[static_cast<std::size_t>(i)]);
    ++group;
  }
  std::reverse(out.begin(), out.end());
  return out;
}

std::string format_percent_int(double percent) {
  if (!(percent > 0)) percent = 0;
  if (percent > 999) percent = 999;
  char buf[32];
  format_c(buf, sizeof buf, "%.0f%%", percent);
  return buf_string(buf);
}

std::string format_cpu_cell(double percent) {
  if (!(percent > 0)) percent = 0;
  if (percent > 9999) percent = 9999;
  char buf[32];
  format_c(buf, sizeof buf, "%.1f", percent);
  return buf_string(buf);
}

std::string format_load(double load) {
  if (!(load >= 0)) load = 0;
  char buf[32];
  format_c(buf, sizeof buf, "%.2f", load);
  return buf_string(buf);
}

std::string format_freq(double mhz) {
  if (!(mhz > 0)) return "";
  char buf[32];
  if (mhz >= 1000.0) format_c(buf, sizeof buf, "%.1f GHz", mhz / 1000.0);
  else format_c(buf, sizeof buf, "%.0f MHz", mhz);
  return buf_string(buf);
}

std::string format_speed(int mbps) {
  if (mbps <= 0) return "";
  char buf[32];
  if (mbps >= 1000 && mbps % 1000 == 0) format_c(buf, sizeof buf, "%d Gbit/s", mbps / 1000);
  else format_c(buf, sizeof buf, "%d Mbit/s", mbps);
  return buf_string(buf);
}

std::string summary_text(const Snapshot& snap, Page page, const Proc* selected) {
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out << "Lunduke System Monitor\n";
  out << "Page: " << page_title(page) << "\n";
  out << "Uptime: " << format_uptime(snap.uptime) << "\n";
  out << "CPU: " << format_percent_int(snap.cpu_busy);
  if (snap.mhz > 0) out << "  " << snap.threads << " threads  " << format_freq(snap.mhz);
  out << "\n";
  if (snap.has_load) out << "Load: " << format_load(snap.load1) << "\n";
  if (snap.temp_c >= 0) out << "Temperature: " << static_cast<int>(std::lround(snap.temp_c)) << " C\n";
  if (snap.mem_total) {
    const uint64_t used =
        snap.mem_available <= snap.mem_total ? snap.mem_total - snap.mem_available : 0;
    out << "Memory: " << format_gb_pair(used, snap.mem_total) << "\n";
    out << "  Apps " << format_gb1(static_cast<double>(snap.mem.apps))
        << "  Kernel " << format_gb1(static_cast<double>(snap.mem.kernel))
        << "  Shared " << format_gb1(static_cast<double>(snap.mem.shared))
        << "  Cache " << format_gb1(static_cast<double>(snap.mem.cache))
        << "  Free " << format_gb1(static_cast<double>(snap.mem.free)) << "\n";
  }
  out << "Swap: " << format_gb_pair(snap.swap_total > snap.swap_free ? snap.swap_total - snap.swap_free : 0,
                                    snap.swap_total)
      << "\n";
  if (!snap.primary_iface.empty()) {
    out << "Network " << snap.primary_iface << ": down " << format_rate(snap.rx_bps)
        << "  up " << format_rate(snap.tx_bps) << "\n";
  }
  out << "Disk: read " << format_rate(snap.disk_read_bps) << "  write " << format_rate(snap.disk_write_bps)
      << "\n";
  // process_detail < 0 means this sample did not walk /proc. Zero is "not counted",
  // so Copy and Save Snapshot must not report a process count of zero.
  if (snap.process_detail >= 0) {
    out << "Processes: " << format_count(static_cast<uint64_t>(snap.process_count))
        << "  Threads: " << format_count(static_cast<uint64_t>(snap.thread_count)) << "\n";
  }
  if (selected) {
    out << "Selected: " << selected->name << "  PID " << selected->pid << "  CPU "
        << format_cpu_cell(selected->cpu) << "  Mem " << format_bytes(static_cast<double>(selected->rss_bytes))
        << "  nice " << selected->nice << "  threads " << selected->threads << "\n";
    if (!selected->cmdline.empty()) out << "Command: " << selected->cmdline << "\n";
  }
  return out.str();
}

}  // namespace lsm
