// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "model.hpp"

#include <string>
#include <utility>
#include <vector>

namespace lsm {

bool parse_stat(const std::string& text, std::vector<CpuTimes>& out);
bool parse_meminfo(const std::string& text, MemRaw& out);
bool parse_netdev(const std::string& text, std::vector<Iface>& out);
bool parse_diskstats(const std::string& text, std::vector<Disk>& out);
bool parse_loadavg(const std::string& text, double& load1);
bool parse_uptime(const std::string& text, double& seconds);
bool parse_pid_stat(const std::string& text, PidStat& out);
bool parse_pid_statm(const std::string& text, PidStatm& out);
bool parse_route(const std::string& text, std::string& iface);
bool parse_wireless(const std::string& text, std::vector<std::pair<std::string, int>>& out);
bool parse_cpuinfo(const std::string& text, CpuInfo& out);

MemParts mem_parts(const MemRaw& raw);
void cpu_delta(CpuTimes& cur, const CpuTimes& prev);
double proc_cpu_percent(uint64_t ticks_prev, uint64_t ticks_cur, double dt_sec, long hz);

std::string display_name(const std::string& comm, const std::string& cmdline);

std::vector<FlatProc> flatten_processes(const std::vector<Proc>& procs,
                                        const std::string& filter, SortKey key,
                                        bool descending, bool tree);

}  // namespace lsm
