// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "actions.hpp"

#include <fcntl.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <string>

namespace lsm {
namespace {

bool accessible(int pid, bool allow_self, std::string& error) {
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
  return true;
}

}  // namespace

ActionResult signal_process(int pid, int sig) {
  ActionResult result;
  if (!accessible(pid, false, result.message)) return result;
  if (kill(pid, sig) != 0) {
    result.message = std::strerror(errno);
    return result;
  }
  result.ok = true;
  result.message = sig == SIGKILL ? "Killed PID " + std::to_string(pid)
                                  : "Asked PID " + std::to_string(pid) + " to quit";
  return result;
}

ActionResult renice_process(int pid, int nice_value) {
  ActionResult result;
  if (nice_value < -20) nice_value = -20;
  if (nice_value > 19) nice_value = 19;
  if (!accessible(pid, true, result.message)) return result;
  if (setpriority(PRIO_PROCESS, pid, nice_value) != 0) {
    result.message = std::strerror(errno);
    return result;
  }
  result.ok = true;
  result.message = "Priority set to " + std::to_string(nice_value);
  return result;
}

}  // namespace lsm
