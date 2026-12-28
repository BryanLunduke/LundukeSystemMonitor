// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "actions.hpp"
#include "args.hpp"
#include "format.hpp"
#include "model.hpp"
#include "parse.hpp"
#include "sample.hpp"
#include "settings.hpp"

#include <glib.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <clocale>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <thread>

namespace {

int failures = 0;

void check(bool cond, const char* file, int line, const char* text) {
  if (cond) return;
  std::cerr << file << ":" << line << "  " << text << "\n";
  ++failures;
}

#define CHECK(cond) check(static_cast<bool>(cond), __FILE__, __LINE__, #cond)

std::string slurp(const std::string& path) {
  std::ifstream in(path);
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

}  // namespace

int main() {
  char tmpl[] = "/tmp/lsm-test-XXXXXX";
  char* dir = mkdtemp(tmpl);
  if (!dir) return 2;
  setenv("HOME", dir, 1);
  setenv("XDG_CONFIG_HOME", dir, 1);

  std::vector<lsm::CpuTimes> cpus;
  CHECK(lsm::parse_stat(slurp(std::string(FIXTURE_DIR) + "/proc/stat"), cpus));
  CHECK(cpus.size() == 3);
  CHECK(cpus[0].name == "cpu");
  CHECK(cpus[0].user == 1000);
  CHECK(cpus[0].system == 500);
  CHECK(cpus[0].idle == 8500);
  CHECK(cpus[0].irq == 100);
  CHECK(cpus[1].name == "cpu0");
  CHECK(cpus[2].name == "cpu1");

  lsm::CpuTimes next = cpus[0];
  next.user = 1100;
  next.system = 600;
  next.idle = 8600;
  next.irq = 120;
  next.softirq = 60;
  lsm::cpu_delta(next, cpus[0]);
  CHECK(std::fabs(next.busy - (230.0 / 330.0 * 100.0)) < 0.01);
  CHECK(std::fabs(next.kernel - (130.0 / 330.0 * 100.0)) < 0.01);

  lsm::CpuTimes backward = cpus[0];
  backward.user = 1;
  lsm::cpu_delta(backward, cpus[0]);
  CHECK(backward.busy == 0);

  lsm::MemRaw mem;
  CHECK(lsm::parse_meminfo(slurp(std::string(FIXTURE_DIR) + "/proc/meminfo"), mem));
  CHECK(mem.total == 32768000ull * 1024ull);
  CHECK(mem.has_available);
  CHECK(mem.available == 13316915ull * 1024ull);
  lsm::MemParts parts = lsm::mem_parts(mem);
  CHECK(parts.cache / 1024 == 9005466ull);
  CHECK(parts.shared / 1024 == 943718ull);
  CHECK(parts.kernel / 1024 == 851968ull);
  CHECK(parts.free / 1024 == 7969177ull);
  CHECK(parts.apps / 1024 == 13997671ull);
  CHECK(parts.apps + parts.kernel + parts.shared + parts.cache + parts.free == mem.total);

  lsm::MemRaw missing;
  CHECK(lsm::parse_meminfo("MemTotal: 1000 kB\nMemFree: 100 kB\nBuffers: 50 kB\nCached: 25 kB\n", missing));
  CHECK(!missing.has_available);
  CHECK(missing.available == (100 + 50 + 25) * 1024ull);

  std::vector<lsm::Iface> ifaces;
  CHECK(lsm::parse_netdev(slurp(std::string(FIXTURE_DIR) + "/proc/net/dev"), ifaces));
  CHECK(ifaces.size() == 3);
  CHECK(ifaces[0].name == "lo");
  CHECK(ifaces[0].rx_bytes == 1000);
  CHECK(ifaces[0].tx_bytes == 2000);
  CHECK(ifaces[1].name == "eth0");
  CHECK(ifaces[1].rx_bytes == 5000000);
  CHECK(ifaces[1].tx_bytes == 800000);
  CHECK(ifaces[2].name == "wlan0");

  std::vector<lsm::Disk> disks;
  CHECK(lsm::parse_diskstats(slurp(std::string(FIXTURE_DIR) + "/proc/diskstats"), disks));
  CHECK(disks.size() == 2);
  CHECK(disks[0].name == "sda");
  CHECK(disks[0].reads == 100);
  CHECK(disks[0].sectors_read == 2000);
  CHECK(disks[0].writes == 50);
  CHECK(disks[0].sectors_written == 800);
  CHECK(disks[1].name == "loop0");

  double load = 0;
  CHECK(lsm::parse_loadavg(slurp(std::string(FIXTURE_DIR) + "/proc/loadavg"), load));
  CHECK(std::fabs(load - 1.42) < 0.0001);
  double up = 0;
  CHECK(lsm::parse_uptime(slurp(std::string(FIXTURE_DIR) + "/proc/uptime"), up));
  CHECK(up == 274320.0);
  CHECK(lsm::format_uptime(up) == "3d 04:12");
  CHECK(lsm::format_uptime(3661) == "1:01");
  CHECK(lsm::format_uptime(90) == "1m 30s");

  lsm::PidStat st;
  CHECK(lsm::parse_pid_stat(slurp(std::string(FIXTURE_DIR) + "/proc/42/stat"), st));
  CHECK(st.pid == 42);
  CHECK(st.comm == "bash");
  CHECK(st.ppid == 1);
  CHECK(st.utime == 50);
  CHECK(st.stime == 25);
  CHECK(st.threads == 1);
  CHECK(lsm::parse_pid_stat("7 (my (app) name) S 1 0 0 0 -1 0 0 0 0 0 3 4 0 0 20 0 2 0\n", st));
  CHECK(st.comm == "my (app) name");
  CHECK(st.ppid == 1);
  CHECK(st.utime == 3);
  CHECK(st.stime == 4);
  CHECK(st.threads == 2);
  CHECK(!lsm::parse_pid_stat("nope", st));
  CHECK(!lsm::parse_pid_stat("9999999999 (big) S 1 0 0 0 -1 0 0 0 0 0 3 4 0 0 20 0 2 0 200\n", st));
  CHECK(lsm::parse_pid_stat("42 (bash) S 1 42 42 0 -1 0 10 0 0 0 50 25 0 0 20 0 1 0 200 8192 40\n", st));
  CHECK(st.pid == 42);
  CHECK(st.start == 200);

  lsm::PidStatm stm;
  CHECK(lsm::parse_pid_statm(slurp(std::string(FIXTURE_DIR) + "/proc/42/statm"), stm));
  CHECK(stm.resident_pages == 40);
  CHECK(stm.shared_pages == 10);

  std::string route;
  CHECK(lsm::parse_route(slurp(std::string(FIXTURE_DIR) + "/proc/net/route"), route));
  CHECK(route == "eth0");
  std::vector<std::pair<std::string, int>> wifi;
  CHECK(lsm::parse_wireless(slurp(std::string(FIXTURE_DIR) + "/proc/net/wireless"), wifi));
  CHECK(wifi.size() == 1);
  CHECK(wifi[0].first == "wlan0");
  CHECK(wifi[0].second == -54);

  lsm::CpuInfo info;
  CHECK(lsm::parse_cpuinfo(slurp(std::string(FIXTURE_DIR) + "/proc/cpuinfo"), info));
  CHECK(info.threads == 2);
  CHECK(info.cores == 2);
  CHECK(std::fabs(info.mhz - 3800.0) < 0.01);

  CHECK(lsm::display_name("bash", "/bin/bash --login") == "bash");
  CHECK(lsm::display_name("lunduke-system-", "/usr/bin/lunduke-system-monitor") == "lunduke-system-monitor");
  CHECK(lsm::display_name("Web Content", "/usr/lib/firefox/firefox-esr -contentproc") == "Web Content");
  CHECK(lsm::display_name("kthreadd", "") == "kthreadd");

  CHECK(std::fabs(lsm::proc_cpu_percent(100, 150, 0.5, 100) - 100.0) < 0.01);
  CHECK(lsm::proc_cpu_percent(150, 100, 0.5, 100) == 0);

  lsm::Proc init;
  init.pid = 1;
  init.ppid = 0;
  init.name = "init";
  init.cpu = 0.1;
  lsm::Proc bash;
  bash.pid = 2;
  bash.ppid = 1;
  bash.name = "bash";
  bash.cpu = 1;
  lsm::Proc fox;
  fox.pid = 3;
  fox.ppid = 2;
  fox.name = "firefox";
  fox.cpu = 10;
  std::vector<lsm::Proc> procs = {init, bash, fox};
  auto tree = lsm::flatten_processes(procs, "firefox", lsm::SortKey::Cpu, true, true);
  CHECK(tree.size() == 3);
  CHECK(procs[static_cast<std::size_t>(tree[0].index)].name == "init");
  CHECK(procs[static_cast<std::size_t>(tree[2].index)].name == "firefox");
  CHECK(tree[2].depth == 2);
  CHECK(tree[2].prefix.find("└") != std::string::npos);
  auto flat = lsm::flatten_processes(procs, "firefox", lsm::SortKey::Cpu, true, false);
  CHECK(flat.size() == 1);
  CHECK(procs[static_cast<std::size_t>(flat[0].index)].pid == 3);
  auto all = lsm::flatten_processes(procs, "", lsm::SortKey::Cpu, true, false);
  CHECK(all.size() == 3);
  CHECK(procs[static_cast<std::size_t>(all[0].index)].pid == 3);
  init.user = "root";
  init.rss_bytes = 100;
  bash.user = "ada";
  bash.rss_bytes = 40;
  fox.user = "ada";
  fox.rss_bytes = 80;
  procs = {init, bash, fox};
  auto by_name = lsm::flatten_processes(procs, "", lsm::SortKey::Name, false, false);
  CHECK(procs[static_cast<std::size_t>(by_name[0].index)].name == "bash");
  CHECK(procs[static_cast<std::size_t>(by_name[2].index)].name == "init");
  auto by_name_desc = lsm::flatten_processes(procs, "", lsm::SortKey::Name, true, false);
  CHECK(procs[static_cast<std::size_t>(by_name_desc[0].index)].name == "init");
  auto by_pid = lsm::flatten_processes(procs, "", lsm::SortKey::Pid, false, false);
  CHECK(procs[static_cast<std::size_t>(by_pid[0].index)].pid == 1);
  CHECK(procs[static_cast<std::size_t>(by_pid[2].index)].pid == 3);
  auto by_pid_desc = lsm::flatten_processes(procs, "", lsm::SortKey::Pid, true, false);
  CHECK(procs[static_cast<std::size_t>(by_pid_desc[0].index)].pid == 3);
  auto by_user = lsm::flatten_processes(procs, "", lsm::SortKey::User, false, false);
  CHECK(procs[static_cast<std::size_t>(by_user[0].index)].user == "ada");
  CHECK(procs[static_cast<std::size_t>(by_user[2].index)].user == "root");
  auto by_mem = lsm::flatten_processes(procs, "", lsm::SortKey::Mem, true, false);
  CHECK(procs[static_cast<std::size_t>(by_mem[0].index)].rss_bytes == 100);
  CHECK(procs[static_cast<std::size_t>(by_mem[2].index)].rss_bytes == 40);
  auto by_cpu_asc = lsm::flatten_processes(procs, "", lsm::SortKey::Cpu, false, true);
  CHECK(procs[static_cast<std::size_t>(by_cpu_asc[0].index)].name == "init");
  CHECK(procs[static_cast<std::size_t>(by_cpu_asc[1].index)].name == "bash");
  CHECK(procs[static_cast<std::size_t>(by_cpu_asc[2].index)].name == "firefox");
  auto literal = lsm::flatten_processes(procs, ".*[", lsm::SortKey::Name, true, false);
  CHECK(literal.empty());
  lsm::Proc cafe;
  cafe.pid = 9;
  cafe.ppid = 1;
  cafe.name = "caf\xc3\xa9";
  procs.push_back(cafe);
  auto uni = lsm::flatten_processes(procs, "caf\xc3\xa9", lsm::SortKey::Name, true, false);
  CHECK(uni.size() == 1);
  CHECK(procs[static_cast<std::size_t>(uni[0].index)].pid == 9);
  // The filter searches the command line as well as name, comm, user, and pid.
  // A unique argument such as 888001 is not in the displayed name.
  lsm::Proc sleeper;
  sleeper.pid = 42;
  sleeper.ppid = 1;
  sleeper.name = "sleep";
  sleeper.comm = "sleep";
  sleeper.user = "ada";
  sleeper.cmdline = "sleep 888001";
  lsm::Proc script;
  script.pid = 43;
  script.ppid = 1;
  script.name = "python3";
  script.comm = "python3";
  script.user = "root";
  script.cmdline = "/usr/bin/python3 /opt/UniqueScript.PY --flag";
  lsm::Proc other;
  other.pid = 44;
  other.ppid = 1;
  other.name = "bash";
  other.comm = "bash";
  other.user = "ada";
  other.cmdline = "bash --login";
  std::vector<lsm::Proc> filtered = {sleeper, script, other};
  auto by_arg = lsm::flatten_processes(filtered, "888001", lsm::SortKey::Pid, false, false);
  CHECK(by_arg.size() == 1);
  CHECK(filtered[static_cast<std::size_t>(by_arg[0].index)].pid == 42);
  auto by_script = lsm::flatten_processes(filtered, "UNIQUESCRIPT.py", lsm::SortKey::Pid, false, false);
  CHECK(by_script.size() == 1);
  CHECK(filtered[static_cast<std::size_t>(by_script[0].index)].pid == 43);
  auto by_flag = lsm::flatten_processes(filtered, "--FLAG", lsm::SortKey::Pid, false, false);
  CHECK(by_flag.size() == 1);
  CHECK(filtered[static_cast<std::size_t>(by_flag[0].index)].pid == 43);
  auto by_name_filter = lsm::flatten_processes(filtered, "SLEEP", lsm::SortKey::Pid, false, false);
  CHECK(by_name_filter.size() == 1);
  CHECK(filtered[static_cast<std::size_t>(by_name_filter[0].index)].pid == 42);
  auto by_comm_filter = lsm::flatten_processes(filtered, "Python3", lsm::SortKey::Pid, false, false);
  CHECK(by_comm_filter.size() == 1);
  CHECK(filtered[static_cast<std::size_t>(by_comm_filter[0].index)].pid == 43);
  auto by_user_filter = lsm::flatten_processes(filtered, "ROOT", lsm::SortKey::Pid, false, false);
  CHECK(by_user_filter.size() == 1);
  CHECK(filtered[static_cast<std::size_t>(by_user_filter[0].index)].pid == 43);
  auto by_pid_filter = lsm::flatten_processes(filtered, "42", lsm::SortKey::Pid, false, false);
  CHECK(by_pid_filter.size() == 1);
  CHECK(filtered[static_cast<std::size_t>(by_pid_filter[0].index)].pid == 42);
  auto by_miss = lsm::flatten_processes(filtered, "no-such-arg", lsm::SortKey::Pid, false, false);
  CHECK(by_miss.empty());
  std::vector<lsm::Proc> crowd;
  crowd.reserve(1000);
  for (int i = 0; i < 1000; ++i) {
    lsm::Proc proc;
    proc.pid = i + 1;
    proc.ppid = i == 0 ? 0 : 1;
    proc.name = "p" + std::to_string(proc.pid);
    proc.cpu = static_cast<double>(i % 50);
    crowd.push_back(proc);
  }
  auto crowd_rows = lsm::flatten_processes(crowd, "", lsm::SortKey::Cpu, true, true);
  CHECK(crowd_rows.size() == 1000);
  std::string dev = "Inter-|   Receive                                                |  Transmit\n"
                    " face |bytes    packets errs drop fifo frame compressed multicast|bytes    "
                    "packets errs drop fifo colls carrier compressed\n";
  for (int i = 0; i < 40; ++i) {
    dev += " eth" + std::to_string(i) + ": " + std::to_string(1000 + i) +
           " 1 0 0 0 0 0 0 10 1 0 0 0 0 0 0\n";
  }
  std::vector<lsm::Iface> many_if;
  CHECK(lsm::parse_netdev(dev, many_if));
  CHECK(many_if.size() == 40);
  many_if.pop_back();
  CHECK(many_if.size() == 39);

  CHECK(lsm::format_bytes(512) == "512 B");
  CHECK(lsm::format_bytes(9.4 * 1024 * 1024) == "9.4 MB");
  CHECK(lsm::format_bytes(1.80 * 1024 * 1024 * 1024) == "1.80 GB");
  CHECK(lsm::format_bytes(18.6 * 1024.0 * 1024.0 * 1024.0) == "18.6 GB");
  CHECK(lsm::format_rate(2.2 * 1024 * 1024) == "2.2 MB/s");
  CHECK(lsm::format_rate(410 * 1024) == "410 KB/s");
  CHECK(lsm::format_rate(4.0 * 1024) == "4.0 KB/s");
  CHECK(lsm::format_rate(0.4 * 1024) == "0.4 KB/s");
  CHECK(lsm::format_rate(0) == "0 KB/s");
  CHECK(lsm::format_rate(0.4) == "0 KB/s");
  CHECK(lsm::format_rate(50) == "50 B/s");
  CHECK(lsm::format_rate(100) == "0.1 KB/s");
  CHECK(lsm::format_rate(10 * 1024) == "10 KB/s");
  CHECK(lsm::format_rate(1024.0 * 1024.0) == "1.0 MB/s");
  CHECK(lsm::format_rate(1024.0 * 1024.0 * 1024.0) == "1.0 GB/s");
  if (std::setlocale(LC_NUMERIC, "de_DE.UTF-8") != nullptr) {
    CHECK(lsm::format_rate(1.5 * 1024 * 1024) == "1.5 MB/s");
    CHECK(lsm::format_gb_pair(18ull * 1024 * 1024 * 1024, 31ull * 1024 * 1024 * 1024).find("18.0 / 31.0 GB") == 0);
    CHECK(lsm::format_load(1.25) == "1.25");
    CHECK(lsm::format_cpu_cell(14.62) == "14.6");
    std::setlocale(LC_NUMERIC, "C");
  }
  CHECK(lsm::format_count(1108) == "1,108");
  CHECK(lsm::format_count(241) == "241");
  CHECK(std::fabs(lsm::unit_scale(0.7, 0, 1) - 0.7) < 1e-9);
  CHECK(lsm::unit_scale(0, 0, 1) == 0);
  CHECK(lsm::unit_scale(1, 0, 1) == 1);
  CHECK(lsm::unit_scale(2, 0, 1) == 1);
  CHECK(lsm::unit_scale(-0.2, 0, 1) == 0);
  CHECK(lsm::unit_scale(std::nan(""), 0, 1) == 0);
  CHECK(lsm::unit_scale(0.5, 0, std::numeric_limits<double>::infinity()) == 0);
  CHECK(lsm::format_percent_int(24.2) == "24%");
  CHECK(lsm::format_cpu_cell(14.62) == "14.6");
  CHECK(lsm::format_freq(3800) == "3.8 GHz");
  CHECK(lsm::format_speed(1000) == "1 Gbit/s");
  CHECK(lsm::format_gb_pair(18ull * 1024 * 1024 * 1024, 31ull * 1024 * 1024 * 1024).find("18.0 / 31.0 GB") == 0);

  lsm::Snapshot snap = lsm::sample_once(std::string(FIXTURE_DIR) + "/proc", std::string(FIXTURE_DIR) + "/sys", nullptr);
  CHECK(snap.threads == 2);
  CHECK(snap.cores == 2);
  CHECK(std::fabs(snap.mhz - 3800) < 0.1);
  CHECK(snap.has_load);
  CHECK(std::fabs(snap.load1 - 1.42) < 0.001);
  CHECK(std::fabs(snap.uptime - 274320) < 0.1);
  CHECK(std::fabs(snap.temp_c - 54) < 0.1);
  CHECK(snap.primary_iface == "eth0");
  CHECK(snap.mem_total == 32768000ull * 1024ull);
  CHECK(snap.process_count == 2);
  lsm::SampleOptions counts;
  counts.processes = lsm::ProcessDetail::Counts;
  counts.slow = false;
  lsm::Snapshot light = lsm::sample_once(std::string(FIXTURE_DIR) + "/proc", std::string(FIXTURE_DIR) + "/sys",
                                         &snap, counts);
  CHECK(light.process_count == 2);
  CHECK(!light.processes_detailed);
  CHECK(light.procs.size() == 2);
  CHECK(light.procs[0].cmdline.empty());
  CHECK(light.procs[1].cmdline.empty());
  CHECK(std::fabs(light.mhz - snap.mhz) < 0.1);
  CHECK(std::fabs(light.temp_c - snap.temp_c) < 0.1);
  CHECK(light.process_detail == 0);
  lsm::SampleOptions none;
  none.processes = lsm::ProcessDetail::None;
  lsm::Snapshot quiet = lsm::sample_once(std::string(FIXTURE_DIR) + "/proc",
                                         std::string(FIXTURE_DIR) + "/sys", &snap, none);
  CHECK(quiet.process_count == 0);
  CHECK(quiet.thread_count == 0);
  CHECK(quiet.procs.empty());
  CHECK(quiet.process_detail == -1);
  CHECK(quiet.mem_total == snap.mem_total);
  const std::string quiet_summary = lsm::summary_text(quiet, lsm::Page::Overview, nullptr);
  CHECK(quiet_summary.find("Processes:") == std::string::npos);
  CHECK(quiet_summary.find("Memory:") != std::string::npos);
  lsm::SampleOptions resident;
  resident.processes = lsm::ProcessDetail::Resident;
  lsm::Snapshot mem_page = lsm::sample_once(std::string(FIXTURE_DIR) + "/proc",
                                            std::string(FIXTURE_DIR) + "/sys", &snap, resident);
  CHECK(mem_page.process_detail == 1);
  CHECK(!mem_page.processes_detailed);
  bool biggest_named = false;
  for (const lsm::Proc& proc : mem_page.procs) {
    if (proc.pid == 42) {
      biggest_named = proc.name == "bash" && proc.rss_bytes > 0 && !proc.cmdline.empty();
    }
  }
  CHECK(biggest_named);
  bool saw_bash = false;
  const long page = sysconf(_SC_PAGESIZE);
  for (const lsm::Proc& proc : snap.procs) {
    if (proc.pid == 42) {
      saw_bash = true;
      CHECK(proc.name == "bash");
      CHECK(proc.ppid == 1);
      CHECK(proc.rss_bytes == 40ull * static_cast<unsigned long>(page));
      CHECK(!proc.user.empty());
    }
  }
  CHECK(saw_bash);
  bool eth_up = false;
  for (const lsm::Iface& iface : snap.ifaces) {
    if (iface.name == "eth0") {
      eth_up = iface.up && iface.speed_mbps == 1000;
    }
    if (iface.name == "wlan0") CHECK(iface.has_signal && iface.signal_dbm == -54);
  }
  CHECK(eth_up);
  CHECK(!snap.has_delta);
  const std::string summary = lsm::summary_text(snap, lsm::Page::Network, nullptr);
  CHECK(summary.find("Lunduke System Monitor") != std::string::npos);
  CHECK(summary.find("Network eth0:") != std::string::npos);
  CHECK(summary.find("Processes:") != std::string::npos);
  CHECK(summary.find("Disk:") != std::string::npos);
  {
    const std::string path = std::string(dir) + "/snapshot.txt";
    std::ofstream out(path);
    out << summary;
    out.close();
    CHECK(std::filesystem::file_size(path) > 40);
  }
  lsm::Snapshot again =
      lsm::sample_once(std::string(FIXTURE_DIR) + "/proc", std::string(FIXTURE_DIR) + "/sys", &snap);
  CHECK(again.has_delta);
  CHECK(again.cpu_busy == 0);

  std::vector<lsm::CpuTimes> empty_cpus;
  CHECK(!lsm::parse_stat("", empty_cpus));
  CHECK(empty_cpus.empty());
  CHECK(!lsm::parse_netdev("not a table\n", ifaces));

  lsm::Settings settings;
  settings.width = 800;
  settings.height = 600;
  settings.page = lsm::Page::Memory;
  settings.interval_ms = 2000;
  settings.compact = true;
  settings.confirm_end = false;
  settings.sort = lsm::SortKey::Mem;
  settings.tree = false;
  settings.save();
  lsm::Settings loaded;
  loaded.load();
  CHECK(loaded.width == 800);
  CHECK(loaded.height == 600);
  CHECK(loaded.page == lsm::Page::Memory);
  CHECK(loaded.interval_ms == 2000);
  CHECK(loaded.compact);
  CHECK(!loaded.confirm_end);
  CHECK(loaded.sort == lsm::SortKey::Mem);
  CHECK(!loaded.tree);
  {
    std::ofstream junk(lsm::settings_path());
    junk << "this is not an ini file {{{";
  }
  lsm::Settings broken;
  broken.load();
  CHECK(broken.width == 480);

  auto refused = lsm::signal_process(1, SIGTERM);
  CHECK(!refused.ok);
  auto self = lsm::signal_process(static_cast<int>(getpid()), SIGTERM);
  CHECK(!self.ok);
  auto gone = lsm::signal_process(1 << 30, SIGTERM);
  CHECK(!gone.ok);
  auto nice = lsm::renice_process(static_cast<int>(getpid()), 0);
  CHECK(nice.ok);
  if (geteuid() != 0) {
    auto denied = lsm::renice_process(static_cast<int>(getpid()), -1);
    CHECK(!denied.ok);
    lsm::renice_process(static_cast<int>(getpid()), 0);
  }

  CHECK(!lsm::sample_gap_ok(0));
  CHECK(!lsm::sample_gap_ok(-4));
  CHECK(!lsm::sample_gap_ok(600));
  CHECK(lsm::sample_gap_ok(1));
  CHECK(lsm::sample_gap_ok(30));

  lsm::History hist;
  for (int i = 0; i < 120; ++i) hist.push(i, 0, 0.5, 0.6, 1000, 2000);
  CHECK(hist.cpu.size() == lsm::History::cap);
  CHECK(hist.mem.size() == lsm::History::cap);
  CHECK(hist.cpu.front() == 120 - static_cast<double>(lsm::History::cap));
  CHECK(hist.cpu.back() == 119);
  CHECK(hist.rx.back() == 1000);
  CHECK(hist.tx.back() == 2000);

  lsm::CpuTimes wrapped = cpus[0];
  wrapped.user = 1;
  wrapped.idle = 1;
  lsm::cpu_delta(wrapped, cpus[0]);
  CHECK(wrapped.busy == 0);
  CHECK(lsm::proc_cpu_percent(5000, 10, 1.0, 100) == 0);
  CHECK(lsm::proc_cpu_percent(0, 50, 600.0, 100) < 1.0);

  lsm::MemRaw noswap;
  CHECK(lsm::parse_meminfo("MemTotal: 8000 kB\nMemFree: 1000 kB\nMemAvailable: 2000 kB\n", noswap));
  CHECK(noswap.swap_total == 0);
  CHECK(noswap.swap_free == 0);
  lsm::MemParts noswap_parts = lsm::mem_parts(noswap);
  CHECK(noswap_parts.apps + noswap_parts.kernel + noswap_parts.shared + noswap_parts.cache +
            noswap_parts.free ==
        noswap.total);

  {
    const std::string tree = std::string(dir) + "/tree";
    std::filesystem::remove_all(tree);
    std::filesystem::copy(std::string(FIXTURE_DIR), tree, std::filesystem::copy_options::recursive);
    {
      std::ofstream stat(tree + "/proc/stat");
      stat << "cpu  1000 0 500 8500 0 100 50 0 0 0\n";
      for (int i = 69; i >= 0; --i) {
        stat << "cpu" << i << " 10 0 10 100 0 0 0 0 0 0\n";
      }
      stat << "intr 1\nctxt 1\nbtime 1\nprocesses 1\nprocs_running 1\nprocs_blocked 0\n";
    }
    lsm::Snapshot many =
        lsm::sample_once(tree + "/proc", tree + "/sys", nullptr);
    CHECK(many.cpus.size() == 71);
    CHECK(many.cpus[1].name == "cpu0");
    CHECK(many.cpus[2].name == "cpu1");
    CHECK(many.cpus[10].name == "cpu9");
    CHECK(many.cpus[70].name == "cpu69");

    const std::string empty_sys = std::string(dir) + "/no-sys";
    std::filesystem::create_directory(empty_sys);
    lsm::Snapshot cold = lsm::sample_once(tree + "/proc", empty_sys, nullptr);
    CHECK(cold.temp_c < 0);

    usleep(20000);
    lsm::Snapshot first = lsm::sample_once(tree + "/proc", tree + "/sys", nullptr);
    {
      std::ofstream dev(tree + "/proc/net/dev");
      dev << "Inter-|   Receive                                                |  Transmit\n"
          << " face |bytes    packets errs drop fifo frame compressed multicast|bytes    "
             "packets errs drop fifo colls carrier compressed\n"
          << "    lo: 1000 10 0 0 0 0 0 0 2000 10 0 0 0 0 0 0\n"
          << "  eth0: 100 1 0 0 0 0 0 0 50 1 0 0 0 0 0 0\n"
          << " wlan0: 1500 5 0 0 0 0 0 0 800 4 0 0 0 0 0 0\n";
    }
    lsm::Snapshot wrapped_net = lsm::sample_once(tree + "/proc", tree + "/sys", &first);
    bool saw_eth = false;
    for (const lsm::Iface& iface : wrapped_net.ifaces) {
      if (iface.name == "eth0") {
        saw_eth = true;
        CHECK(iface.rx_bps < 1000);
        CHECK(iface.tx_bps < 1000);
      }
    }
    CHECK(saw_eth);
    CHECK(wrapped_net.rx_bps < 1.0e9);

    {
      std::ofstream dev(tree + "/proc/net/dev");
      dev << "Inter-|   Receive                                                |  Transmit\n"
          << " face |bytes    packets errs drop fifo frame compressed multicast|bytes    "
             "packets errs drop fifo colls carrier compressed\n"
          << "    lo: 1000 10 0 0 0 0 0 0 2000 10 0 0 0 0 0 0\n"
          << " wlan0: 9000 5 0 0 0 0 0 0 4000 4 0 0 0 0 0 0\n";
    }
    lsm::Snapshot gone_if = lsm::sample_once(tree + "/proc", tree + "/sys", &wrapped_net);
    bool still_eth = false;
    for (const lsm::Iface& iface : gone_if.ifaces) {
      if (iface.name == "eth0") still_eth = true;
    }
    CHECK(!still_eth);
    CHECK(gone_if.primary_iface == "wlan0");
    CHECK(gone_if.rx_bps < 1.0e9);
  }

  {
    lsm::Settings good;
    good.width = 800;
    good.height = 500;
    good.save();
    chmod(lsm::config_directory().c_str(), 0555);
    lsm::Settings blocked;
    blocked.width = 999;
    blocked.save();
    lsm::Settings kept;
    kept.load();
    CHECK(kept.width == 800);
    CHECK(kept.height == 500);
    chmod(lsm::config_directory().c_str(), 0700);
  }

  if (access("/proc/2", F_OK) == 0 && geteuid() != 0) {
    auto other = lsm::signal_process(2, SIGTERM);
    CHECK(!other.ok);
    CHECK(other.message.find("own processes") != std::string::npos);
  }
  if (geteuid() != 0) {
    bool saw_other = false;
    for (const auto& ent : std::filesystem::directory_iterator("/proc")) {
      const std::string name = ent.path().filename().string();
      bool digits = !name.empty();
      for (char c : name) {
        if (c < '0' || c > '9') digits = false;
      }
      if (!digits) continue;
      const int pid = std::stoi(name);
      if (pid <= 1) continue;
      struct stat st {};
      if (stat(ent.path().c_str(), &st) != 0 || st.st_uid == geteuid()) continue;
      auto denied = lsm::signal_process(pid, SIGTERM);
      CHECK(!denied.ok);
      CHECK(denied.message.find("own processes") != std::string::npos);
      auto nice = lsm::renice_process(pid, 0);
      CHECK(!nice.ok);
      saw_other = true;
      break;
    }
    CHECK(saw_other);
  }

  {
    const pid_t child = fork();
    if (child == 0) {
      sleep(30);
      _exit(0);
    }
    CHECK(child > 0);
    if (child > 0) {
      auto term = lsm::signal_process(child, SIGTERM);
      CHECK(term.ok);
      int status = 0;
      CHECK(waitpid(child, &status, 0) == child);
      CHECK(WIFSIGNALED(status));
      auto after = lsm::signal_process(child, SIGTERM);
      CHECK(!after.ok);
    }
  }

  {
    const pid_t child = fork();
    if (child == 0) {
      sleep(30);
      _exit(0);
    }
    CHECK(child > 0);
    if (child > 0) {
      auto killed = lsm::signal_process(child, SIGKILL);
      CHECK(killed.ok);
      int status = 0;
      CHECK(waitpid(child, &status, 0) == child);
      CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL);
    }
  }

  {
    const pid_t child = fork();
    if (child == 0) {
      sleep(30);
      _exit(0);
    }
    CHECK(child > 0);
    if (child > 0) {
      auto wrong = lsm::signal_process(child, SIGTERM, 1);
      CHECK(!wrong.ok);
      CHECK(wrong.message.find("no longer running") != std::string::npos);
      CHECK(kill(child, 0) == 0);
      auto bumped = lsm::renice_process(child, 5);
      CHECK(bumped.ok);
      errno = 0;
      const int nice_now = getpriority(PRIO_PROCESS, child);
      CHECK(errno == 0 && nice_now == 5);
      if (geteuid() != 0) {
        auto denied = lsm::renice_process(child, -5);
        CHECK(!denied.ok);
      }
      kill(child, SIGKILL);
      int status = 0;
      waitpid(child, &status, 0);
    }
  }

  {
    const pid_t child = fork();
    if (child == 0) _exit(0);
    CHECK(child > 0);
    if (child > 0) {
      for (int i = 0; i < 50; ++i) {
        std::ifstream in("/proc/" + std::to_string(child) + "/stat");
        std::string stat((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const auto close = stat.rfind(')');
        if (close != std::string::npos && close + 2 < stat.size() && stat[close + 2] == 'Z') break;
        usleep(10000);
      }
      auto term = lsm::signal_process(child, SIGTERM);
      CHECK(!term.ok);
      CHECK(term.message.find("zombie") != std::string::npos);
      auto nice = lsm::renice_process(child, 5);
      CHECK(!nice.ok);
      int status = 0;
      waitpid(child, &status, 0);
    }
  }

  {
    const std::string tree = std::string(dir) + "/exec-tree";
    std::filesystem::remove_all(tree);
    std::filesystem::copy(std::string(FIXTURE_DIR), tree, std::filesystem::copy_options::recursive);
    const std::string proc = tree + "/proc";
    const std::string sys = tree + "/sys";
    lsm::ProcCache cache;
    lsm::SampleOptions full;
    full.cache = &cache;
    lsm::Snapshot first = lsm::sample_once(proc, sys, nullptr, full);
    const lsm::Proc* bash = nullptr;
    for (const lsm::Proc& proc_row : first.procs) {
      if (proc_row.pid == 42) bash = &proc_row;
    }
    CHECK(bash && bash->name == "bash");
    lsm::Snapshot again = lsm::sample_once(proc, sys, &first, full);
    const lsm::Proc* still = nullptr;
    for (const lsm::Proc& proc_row : again.procs) {
      if (proc_row.pid == 42) still = &proc_row;
    }
    CHECK(still && still->name == "bash");
    {
      std::ifstream in(proc + "/42/stat");
      std::string stat((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      in.close();
      auto at = stat.find("(bash)");
      CHECK(at != std::string::npos);
      if (at != std::string::npos) stat.replace(at, 6, "(otherbin)");
      at = stat.find(" 200 ");
      CHECK(at != std::string::npos);
      if (at != std::string::npos) stat.replace(at, 5, " 900 ");
      std::ofstream out(proc + "/42/stat");
      out << stat;
      std::ofstream cmd(proc + "/42/cmdline", std::ios::binary);
      cmd << "otherbin";
      cmd.put('\0');
    }
    std::filesystem::create_directories(sys + "/class/net/dummy0");
    {
      std::ofstream state(sys + "/class/net/dummy0/operstate");
      state << "up\n";
      std::ofstream speed(sys + "/class/net/dummy0/speed");
      speed << "1000\n";
      std::ifstream devin(proc + "/net/dev");
      std::string dev((std::istreambuf_iterator<char>(devin)), std::istreambuf_iterator<char>());
      devin.close();
      dev += " dummy0: 10 1 0 0 0 0 0 0 10 1 0 0 0 0 0 0\n";
      std::ofstream devout(proc + "/net/dev");
      devout << dev;
      std::ofstream temp(sys + "/class/thermal/thermal_zone0/temp");
      temp << "61000\n";
    }
    lsm::SampleOptions fast;
    fast.cache = &cache;
    fast.slow = false;
    lsm::Snapshot execed = lsm::sample_once(proc, sys, &again, fast);
    const lsm::Proc* renamed = nullptr;
    bool dummy_up = false;
    for (const lsm::Proc& proc_row : execed.procs) {
      if (proc_row.pid == 42) renamed = &proc_row;
    }
    for (const lsm::Iface& iface : execed.ifaces) {
      if (iface.name == "dummy0") dummy_up = iface.up && iface.speed_mbps == 1000;
    }
    CHECK(renamed && renamed->name == "otherbin");
    CHECK(dummy_up);
    CHECK(std::fabs(execed.temp_c - again.temp_c) < 0.1);
    lsm::SampleOptions refresh;
    refresh.cache = &cache;
    refresh.slow = true;
    lsm::Snapshot warmed = lsm::sample_once(proc, sys, &execed, refresh);
    CHECK(std::fabs(warmed.temp_c - 61.0) < 0.1);
  }

  {
    // Exec keeps starttime and changes comm. The name cache must follow comm.
    // A later PID reuse (new starttime, much larger tick count) must not
    // inherit the old CPU baseline.
    const std::string tree = std::string(dir) + "/ident";
    std::filesystem::remove_all(tree);
    std::filesystem::copy(std::string(FIXTURE_DIR), tree, std::filesystem::copy_options::recursive);
    const std::string proc = tree + "/proc";
    const std::string sys = tree + "/sys";
    lsm::ProcCache cache;
    lsm::SampleOptions full;
    full.cache = &cache;
    lsm::Snapshot first = lsm::sample_once(proc, sys, nullptr, full);
    const lsm::Proc* bash = nullptr;
    for (const lsm::Proc& row : first.procs) {
      if (row.pid == 42) bash = &row;
    }
    CHECK(bash && bash->name == "bash" && bash->start == 200);
    {
      std::ifstream in(proc + "/42/stat");
      std::string stat((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      in.close();
      auto at = stat.find("(bash)");
      CHECK(at != std::string::npos);
      if (at != std::string::npos) stat.replace(at, 6, "(otherbin)");
      std::ofstream out(proc + "/42/stat");
      out << stat;
      std::ofstream cmd(proc + "/42/cmdline", std::ios::binary);
      cmd << "/usr/bin/otherbin";
      cmd.put('\0');
      cmd << "--flag";
      cmd.put('\0');
    }
    lsm::Snapshot execed = lsm::sample_once(proc, sys, &first, full);
    const lsm::Proc* renamed = nullptr;
    for (const lsm::Proc& row : execed.procs) {
      if (row.pid == 42) renamed = &row;
    }
    CHECK(renamed && renamed->name == "otherbin");
    CHECK(renamed && renamed->cmdline.find("otherbin") != std::string::npos);
    CHECK(renamed && renamed->start == 200);
    {
      std::ifstream in(proc + "/42/stat");
      std::string stat((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      in.close();
      auto at = stat.find(" 50 25 ");
      CHECK(at != std::string::npos);
      if (at != std::string::npos) stat.replace(at, 7, " 5000 25 ");
      at = stat.find(" 200 ");
      CHECK(at != std::string::npos);
      if (at != std::string::npos) stat.replace(at, 5, " 900 ");
      std::ofstream out(proc + "/42/stat");
      out << stat;
    }
    lsm::Snapshot reused = lsm::sample_once(proc, sys, &execed, full);
    const lsm::Proc* newbie = nullptr;
    for (const lsm::Proc& row : reused.procs) {
      if (row.pid == 42) newbie = &row;
    }
    CHECK(newbie && newbie->start == 900);
    CHECK(newbie && newbie->cpu == 0);
    CHECK(!lsm::sample_gap_ok(0));
    CHECK(!lsm::sample_gap_ok(-5));
    CHECK(lsm::sample_gap_ok(1));
    CHECK(lsm::sample_gap_ok(120));
    CHECK(!lsm::sample_gap_ok(120.1));
  }

  {
    // Disk counters move between slow reads. The rate has to use that whole
    // span. Dividing by the short gap since the copied-forward sample reports
    // several times the real speed. A partition with the same sectors must
    // not be added on top of the whole disk, and a loop device must not count.
    namespace fs = std::filesystem;
    const fs::path tree = fs::temp_directory_path() / "lsm-disk-rate";
    fs::remove_all(tree);
    fs::copy(std::string(FIXTURE_DIR), tree, fs::copy_options::recursive);
    const fs::path proc = tree / "proc";
    const fs::path sys = tree / "sys";
    fs::create_directories(sys / "block" / "sda");
    auto write_disk = [&](unsigned long long sectors) {
      std::ofstream out(proc / "diskstats");
      out << "   8       0 sda 1 0 " << sectors << " 0 2 0 " << sectors << " 0 0 0 0 0 0 0\n";
      out << "   8       1 sda1 1 0 " << sectors << " 0 2 0 " << sectors << " 0 0 0 0 0 0 0\n";
      out << "   7       0 loop0 1 0 " << sectors << " 0 0 0 0 0 0 0 0 0 0 0\n";
    };
    write_disk(1000);
    lsm::SampleOptions slow;
    slow.processes = lsm::ProcessDetail::None;
    slow.slow = true;
    const lsm::Snapshot first = lsm::sample_once(proc.string(), sys.string(), nullptr, slow);
    write_disk(1000 + 10000);
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    lsm::SampleOptions fast;
    fast.processes = lsm::ProcessDetail::None;
    fast.slow = false;
    const lsm::Snapshot held = lsm::sample_once(proc.string(), sys.string(), &first, fast);
    CHECK(held.disk_read_bps == 0);
    CHECK(std::fabs(held.disks_when - first.disks_when) < 1e-6);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    const lsm::Snapshot rated = lsm::sample_once(proc.string(), sys.string(), &held, slow);
    const double elapsed = rated.when - first.disks_when;
    const double gap = rated.when - held.when;
    const double bytes = 10000.0 * 512.0;
    const double expect = bytes / elapsed;
    const double inflated = bytes / gap;
    CHECK(elapsed > gap * 1.8);
    CHECK(std::fabs(rated.disk_read_bps - expect) / expect < 0.08);
    CHECK(std::fabs(rated.disk_write_bps - expect) / expect < 0.08);
    CHECK(rated.disk_read_bps < inflated * 0.7);
    fs::remove_all(tree);
  }

  {
    // /proc/stat is not required to list cores in numeric order. The previous
    // snapshot is stored sorted, so the delta has to match by name after the
    // new sample is sorted. Matching by index reported 0% on every core.
    namespace fs = std::filesystem;
    const fs::path tree = fs::path(dir) / "cpu-order";
    fs::remove_all(tree);
    fs::copy(std::string(FIXTURE_DIR), tree, fs::copy_options::recursive);
    auto write_stat = [&](int bump) {
      std::ofstream stat(tree / "proc" / "stat");
      stat << "cpu  " << (1000 + bump * 40) << " 0 " << (500 + bump * 10) << " " << (8500 + bump * 50)
           << " 0 100 50 0 0 0\n";
      stat << "cpu1  " << (100 + bump * 30) << " 0 50 " << (800 + bump * 10) << " 0 0 0 0 0 0\n";
      stat << "cpu0  " << (800 + bump * 5) << " 0 40 " << (2000 + bump * 80) << " 0 0 0 0 0 0\n";
    };
    write_stat(0);
    lsm::SampleOptions none;
    none.processes = lsm::ProcessDetail::None;
    const lsm::Snapshot first =
        lsm::sample_once((tree / "proc").string(), (tree / "sys").string(), nullptr, none);
    CHECK(first.cpus.size() == 3);
    CHECK(first.cpus[1].name == "cpu0");
    CHECK(first.cpus[2].name == "cpu1");
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    write_stat(1);
    const lsm::Snapshot second =
        lsm::sample_once((tree / "proc").string(), (tree / "sys").string(), &first, none);
    CHECK(second.has_delta);
    CHECK(second.cpus[1].name == "cpu0");
    CHECK(second.cpus[2].name == "cpu1");
    CHECK(second.cpus[1].busy > 1.0);
    CHECK(second.cpus[2].busy > 50.0);
    CHECK(second.cpus[1].busy < 20.0);

    // A newly appeared core must not wipe the aggregate delta.
    {
      std::ofstream stat(tree / "proc" / "stat");
      stat << "cpu  1200 0 540 8700 0 100 50 0 0 0\n";
      stat << "cpu0  820 0 40 2200 0 0 0 0 0 0\n";
      stat << "cpu1  160 0 50 830 0 0 0 0 0 0\n";
      stat << "cpu2  10 0 5 100 0 0 0 0 0 0\n";
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    const lsm::Snapshot hotplug =
        lsm::sample_once((tree / "proc").string(), (tree / "sys").string(), &second, none);
    CHECK(hotplug.has_delta);
    CHECK(hotplug.cpus.size() == 4);
    CHECK(hotplug.cpus[1].busy > 0.0);
    CHECK(hotplug.cpus[3].name == "cpu2");
    CHECK(hotplug.cpus[3].busy == 0.0);
    fs::remove_all(tree);
  }

  auto run_args = [](const std::vector<const char*>& words) {
    std::vector<char*> argv;
    argv.push_back(const_cast<char*>("lunduke-system-monitor"));
    for (const char* word : words) argv.push_back(const_cast<char*>(word));
    return lsm::parse_program_args(static_cast<int>(argv.size()), argv.data());
  };
  {
    const lsm::ProgramArgs args = run_args({"--page=cpu", "--geometry=800x600", "--interval-ms=2500"});
    CHECK(args.ok);
    CHECK(args.page == "cpu");
    CHECK(args.width == 800);
    CHECK(args.height == 600);
    CHECK(args.interval_ms == 2500);
  }
  {
    const lsm::ProgramArgs args = run_args({"--page", "memory", "--geometry", "640x480"});
    CHECK(args.ok);
    CHECK(args.page == "memory");
    CHECK(args.width == 640);
    CHECK(args.height == 480);
  }
  CHECK(!run_args({"--page"}).ok);
  CHECK(!run_args({"--page="}).ok);
  // Every documented page name is accepted, in both spellings.
  for (const char* name : {"overview", "cpu", "memory", "network", "processes"}) {
    const lsm::ProgramArgs split = run_args({"--page", name});
    CHECK(split.ok);
    CHECK(split.page == name);
    const lsm::ProgramArgs joined = run_args({(std::string("--page=") + name).c_str()});
    CHECK(joined.ok);
    CHECK(joined.page == name);
    CHECK(std::string(lsm::page_id(lsm::page_from_id(name))) == name);
  }
  // An unknown page name is an error, not a silent fall back to Overview.
  for (const char* bad : {"--page nope", "--page=nope", "--page CPU", "--page=Processes",
                          "--page process", "--page overview2"}) {
    std::vector<const char*> words;
    std::string text = bad;
    const auto sp = text.find(' ');
    std::string first = text.substr(0, sp);
    std::string second = sp == std::string::npos ? std::string() : text.substr(sp + 1);
    words.push_back(first.c_str());
    if (!second.empty()) words.push_back(second.c_str());
    const lsm::ProgramArgs args = run_args(words);
    CHECK(!args.ok);
    CHECK(args.message.find("unknown page") == 0);
    CHECK(args.message.find("processes") != std::string::npos);
  }
  CHECK(run_args({"--page", "nope"}).message ==
        "unknown page nope (use overview, cpu, memory, network, or processes)");
  CHECK(!run_args({"--geometry"}).ok);
  CHECK(!run_args({"--geometry=10x10"}).ok);
  CHECK(!run_args({"--geometry=800x600extra"}).ok);
  CHECK(!run_args({"--interval-ms"}).ok);
  CHECK(!run_args({"--interval-ms=fast"}).ok);
  CHECK(!run_args({"-"}).ok);
  CHECK(!run_args({"--not-an-option"}).ok);
  {
    const lsm::ProgramArgs args = run_args({"--display=:99", "--name=Lsm", "--sync", "notes.txt"});
    CHECK(args.ok);
    CHECK(args.gtk.size() == 4);
    CHECK(args.gtk[0] == "--display=:99");
    CHECK(args.gtk[1] == "--name=Lsm");
    CHECK(args.gtk[2] == "--sync");
    CHECK(args.gtk[3] == "notes.txt");
  }
  {
    const lsm::ProgramArgs args = run_args({"--class", "LsmClass", "--gtk-module", "gail", "--gdk-debug=events"});
    CHECK(args.ok);
    CHECK(args.gtk.size() == 5);
    CHECK(args.gtk[0] == "--class");
    CHECK(args.gtk[1] == "LsmClass");
    CHECK(args.gtk[2] == "--gtk-module");
    CHECK(args.gtk[3] == "gail");
    CHECK(args.gtk[4] == "--gdk-debug=events");
  }
  CHECK(run_args({"--g-fatal-warnings"}).ok);
  CHECK(run_args({"--disable-crash-handler"}).ok);

  // L1: a command line longer than 180 bytes is cut on a UTF-8 boundary.
  {
    const std::string tree = std::string(dir) + "/utf8-tree";
    std::filesystem::remove_all(tree);
    std::filesystem::copy(std::string(FIXTURE_DIR), tree, std::filesystem::copy_options::recursive);
    const std::string proc = tree + "/proc";
    const std::string sys = tree + "/sys";
    auto cmdline_of = [&](const std::string& bytes) {
      {
        std::ofstream cmd(proc + "/42/cmdline", std::ios::binary);
        cmd.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        cmd.put('\0');
      }
      lsm::SampleOptions full;
      full.processes = lsm::ProcessDetail::Full;
      lsm::Snapshot snap = lsm::sample_once(proc, sys, nullptr, full);
      for (const lsm::Proc& row : snap.procs) {
        if (row.pid == 42) return row.cmdline;
      }
      return std::string("<missing>");
    };
    // 179 ASCII bytes followed by a 3-byte euro sign straddling byte 180.
    std::string euro = std::string(179, 'a') + "\xe2\x82\xac" + "tail";
    std::string cut = cmdline_of(euro);
    CHECK(cut.size() == 179);
    CHECK(g_utf8_validate(cut.c_str(), static_cast<gssize>(cut.size()), nullptr));
    // 177 ASCII bytes followed by euro: the whole character ends at byte 180.
    std::string fits = std::string(177, 'b') + "\xe2\x82\xac" + "tail";
    cut = cmdline_of(fits);
    CHECK(cut == std::string(177, 'b') + "\xe2\x82\xac");
    // 178 ASCII bytes followed by euro: the euro crosses byte 180 and is dropped.
    std::string cross = std::string(178, 'f') + "\xe2\x82\xac" + "tail";
    cut = cmdline_of(cross);
    CHECK(cut == std::string(178, 'f'));
    CHECK(g_utf8_validate(cut.c_str(), static_cast<gssize>(cut.size()), nullptr));
    CHECK(g_utf8_validate(cut.c_str(), static_cast<gssize>(cut.size()), nullptr));
    // 179 ASCII bytes followed by a 2-byte character.
    std::string two = std::string(179, 'c') + "\xc3\xa9" + "zz";
    cut = cmdline_of(two);
    CHECK(cut.size() == 179);
    CHECK(g_utf8_validate(cut.c_str(), static_cast<gssize>(cut.size()), nullptr));
    // A 4-byte character starting at byte 177.
    std::string four = std::string(177, 'd') + "\xf0\x9f\x98\x80" + "zz";
    cut = cmdline_of(four);
    CHECK(cut.size() == 177);
    CHECK(g_utf8_validate(cut.c_str(), static_cast<gssize>(cut.size()), nullptr));
    // Plain ASCII still truncates at exactly 180.
    cut = cmdline_of(std::string(200, 'e'));
    CHECK(cut.size() == 180);
    // The memory page reads command lines of the largest processes too.
    {
      std::ofstream cmd(proc + "/42/cmdline", std::ios::binary);
      cmd.write(euro.data(), static_cast<std::streamsize>(euro.size()));
      cmd.put('\0');
      std::ofstream statm(proc + "/42/statm");
      statm << "100 90 10 1 0 20 0\n";
    }
    lsm::SampleOptions resident;
    resident.processes = lsm::ProcessDetail::Resident;
    lsm::Snapshot mem = lsm::sample_once(proc, sys, nullptr, resident);
    bool saw = false;
    for (const lsm::Proc& row : mem.procs) {
      if (row.pid == 42 && !row.cmdline.empty()) {
        saw = true;
        CHECK(row.cmdline.size() == 179);
        CHECK(g_utf8_validate(row.cmdline.c_str(), static_cast<gssize>(row.cmdline.size()), nullptr));
      }
    }
    CHECK(saw);
    std::filesystem::remove_all(tree);
  }

  if (failures) {
    std::cerr << failures << " checks failed\n";
    return 1;
  }
  std::cout << "parse tests ok\n";
  return 0;
}
