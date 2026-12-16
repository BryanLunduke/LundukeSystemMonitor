// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "actions.hpp"

#include "parse.hpp"

#include <fcntl.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>

namespace lsm {
namespace {

bool read_pid_stat(int pid, PidStat& out) {
  std::ifstream in("/proc/" + std::to_string(pid) + "/stat");
  if (!in) return false;
  const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  return parse_pid_stat(text, out);
}

bool accessible(int pid, bool allow_self, uint64_t expect_start, std::string& error) {
  if (pid <= 1) {
    error = "Refusing to change PID " + std::to_string(pid);
    return false;
  }
  if (!allow_self && pid == getpid()) {
    error = "Refusing to signal this monitor";
    return false;
  }
  const std::string path = "/proc/" + std::to_string(pid);
  const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) {
    error = "That process is no longer running";
    return false;
  }
  struct stat st {};
  const int rc = fstat(fd, &st);
  close(fd);
  if (rc != 0) {
    error = "That process is no longer running";
    return false;
  }
  if (geteuid() != 0 && st.st_uid != geteuid()) {
    error = "You can only signal your own processes";
    return false;
  }
  PidStat id;
  if (!read_pid_stat(pid, id)) {
    error = "That process is no longer running";
    return false;
  }
  if (id.state == 'Z') {
    error = "That process is a zombie";
    return false;
  }
  // The number was reused between the click and the signal.
  if (expect_start != 0 && id.start != 0 && id.start != expect_start) {
    error = "That process is no longer running";
    return false;
  }
  return true;
}

}  // namespace

ActionResult signal_process(int pid, int sig, uint64_t start) {
  ActionResult result;
  if (!accessible(pid, false, start, result.message)) return result;
  if (kill(pid, sig) != 0) {
    result.message = std::strerror(errno);
    return result;
  }
  result.ok = true;
  result.message = sig == SIGKILL ? "Killed PID " + std::to_string(pid)
                                  : "Asked PID " + std::to_string(pid) + " to quit";
  return result;
}

ActionResult renice_process(int pid, int nice_value, uint64_t start) {
  ActionResult result;
  if (nice_value < -20) nice_value = -20;
  if (nice_value > 19) nice_value = 19;
  if (!accessible(pid, true, start, result.message)) return result;
  if (setpriority(PRIO_PROCESS, pid, nice_value) != 0) {
    result.message = std::strerror(errno);
    return result;
  }
  result.ok = true;
  result.message = "Priority set to " + std::to_string(nice_value);
  return result;
}

}  // namespace lsm
